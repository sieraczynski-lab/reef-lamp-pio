#include <Arduino.h>
#include <Adafruit_PWMServoDriver.h>
#include <ArduinoOTA.h>
#include <DallasTemperature.h>
#include <ESPmDNS.h>
#include <OneWire.h>
#include <WiFi.h>
#include <Wire.h>
#include <esp_wifi.h>

#include <cmath>
#include <ctime>

#include "app_context.h"
#include "config_manager.h"
#include "mqtt_handler.h"
#include "web_server_handler.h"

namespace
{

    constexpr const char *kDeviceName = "reef-lamp";
    constexpr uint8_t kPcaAddress = 0x40;
    constexpr uint8_t kPinSda = 1;
    constexpr uint8_t kPinScl = 2;
    constexpr uint8_t kPinOe = 5; // OE active-low
    constexpr uint8_t kPinOneWire = 3;
    constexpr uint8_t kPinCoverFan = 4;
    constexpr uint8_t kPcaTempFanChannel = 11; // PCA9685 ch11 - wentylator temperaturowy
    constexpr uint32_t kSchedulerTickMs = 1000;
    constexpr uint32_t kEnergyTickMs = 120000;
    constexpr uint32_t kTempTickMs = 120000;
    constexpr uint32_t kOverrideWindowMs = 10UL * 60UL * 1000UL;
    // Config (NVS) zapisuje sie znacznie rzadziej niz licza sie liczniki energii w RAM -
    // co 120s zapisywalismy caly config (kilkaset kluczy) na NVS, co zapelnialo partycje
    // (phy_init zaczynal zglaszac brak miejsca). Odczyt /api/energy_status i tak zawsze
    // widzi aktualne wartosci z RAM, tylko trwaly zapis jest rzadszy.
    constexpr uint32_t kConfigSaveIntervalMs = 10UL * 60UL * 1000UL;

    Adafruit_PWMServoDriver g_pca(kPcaAddress);
    OneWire g_oneWire(kPinOneWire);
    DallasTemperature g_dallas(&g_oneWire);

    // Plynne przejscie recznej zmiany jasnosci (suwak) - bez tego skok np. 10%->50%
    // byl natychmiastowy i straszyl ryby. Harmonogram (applyScheduleNow) pomija
    // kanaly z aktywnym przejsciem, zeby nie przerywac go co sekunde.
    struct ChannelTransition
    {
        bool active = false;
        float fromLevel = 0.0f;
        float toLevel = 0.0f;
        uint32_t startMs = 0;
        uint32_t durationMs = 0;
    };
    ChannelTransition g_channelTransition[CHANNEL_COUNT];

    uint32_t g_lastSchedulerMs = 0;
    uint32_t g_lastEnergyMs = 0;
    uint32_t g_lastTempMs = 0;
    uint32_t g_lastCoverCycleMs = 0;
    uint32_t g_lastConfigSaveMs = 0;
    int g_lastEnergyResetDay = -1;

    // Czy zegar systemowy (NTP) zostal choc raz poprawnie zsynchronizowany od
    // startu. Dopoki to false, currentMinuteOfDay() zwracalby fikcyjna godzine
    // liczona z uptime'u (millis()) - applyScheduleNow() z tego korzysta, wiec
    // musi wiedziec kiedy "godzina" jest prawdziwa a kiedy zmyslona.
    bool g_timeEverSynced = false;

    bool connectSta(uint32_t timeoutMs);
    void startFallbackAp();
    void performBootWifiScan();
    void applyOutputsForCurrentState();
    void updateFanFromTemperature();
    void updateCoverFanCycle();
    void serviceWifiReconnect();

} // namespace

DeviceState g_state;
WiFiConfig g_wifi;
MqttConfig g_mqtt;
volatile bool g_wifiReconnectRequested = false;
volatile bool g_mqttReconnectRequested = false;
bool g_apMode = false;
bool g_wifiConnected = false;

// Wynik skanu WiFi zrobionego na samym poczatku setup(), w czystym trybie STA
// (przed jakimkolwiek AP/polaczeniem) - zeby miec wiarygodny odczyt sygnalu z
// fizycznej lokalizacji urzadzenia, bez niepewnosci skanowania rownolegle z
// wlasnym hotspotem (ESP32 zawodnie skanuje przy jednoczesnie aktywnym AP).
WifiScanEntry g_wifiScanResults[kWifiScanMax];
int g_wifiScanCount = 0;
// WiFi.macAddress() zwraca same zera gdy STA jest akurat nieaktywne (np. po
// przejsciu w tryb AP) - zapisujemy prawdziwy adres raz, gdy STA jest wlaczone.
String g_staMacAddress;
// Ostatni surowy wifi_status_t z proby polaczenia (WL_NO_SSID_AVAIL=1 gdyby
// STA w ogole nie widzialo sieci, WL_CONNECT_FAILED=4 zle haslo, itd.) -
// rozroznia "nie widze sieci wcale" od innych przyczyn niepowodzenia.
int g_lastWifiStatus = -1;

#ifndef FW_VERSION
#define FW_VERSION "reefLamp-dev"
#endif

String firmwareVersion()
{
    return String(FW_VERSION);
}

String firmwareBuildTime()
{
    return String(__DATE__) + " " + String(__TIME__);
}

String firmwareBoard()
{
    return String("esp32-s3-devkitc-1");
}

float clamp01(float x)
{
    if (!isfinite(x))
        return 0.0f;
    if (x < 0.0f)
        return 0.0f;
    if (x > 1.0f)
        return 1.0f;
    return x;
}

int clampInt(int x, int lo, int hi)
{
    if (x < lo)
        return lo;
    if (x > hi)
        return hi;
    return x;
}

bool shouldScheduleToday(int desiredDaysPerMonth)
{
    if (desiredDaysPerMonth <= 0)
        return false;
    int capped = min(desiredDaysPerMonth, 30);
    return (int)(esp_random() % 30) < capped;
}

bool inWindow(int currentMin, int startMin, int endMin)
{
    if (startMin == endMin)
        return false;
    if (startMin < endMin)
        return currentMin >= startMin && currentMin < endMin;
    return currentMin >= startMin || currentMin < endMin;
}

String minToHHMM(int m)
{
    m = ((m % MINUTES_PER_DAY) + MINUTES_PER_DAY) % MINUTES_PER_DAY;
    int h = m / 60;
    int mi = m % 60;
    char buf[6];
    snprintf(buf, sizeof(buf), "%02d:%02d", h, mi);
    return String(buf);
}

int hhmmToMin(const String &s)
{
    if (s.length() < 4)
        return 0;
    int c = s.indexOf(':');
    if (c < 0)
        return 0;
    int h = s.substring(0, c).toInt();
    int m = s.substring(c + 1).toInt();
    return clampInt(h, 0, 23) * 60 + clampInt(m, 0, 59);
}

int currentMinuteOfDay()
{
    struct tm ti;
    if (getLocalTime(&ti, 5))
    {
        g_timeEverSynced = true;
        return ti.tm_hour * 60 + ti.tm_min;
    }
    uint32_t sec = millis() / 1000UL;
    return (sec / 60UL) % MINUTES_PER_DAY;
}

int currentDayMarker()
{
    struct tm ti;
    if (getLocalTime(&ti, 5))
        return (ti.tm_year + 1900) * 1000 + ti.tm_yday;
    return (int)(millis() / 86400000UL);
}

float estimatePowerW()
{
    float total = g_state.idlePowerW;
    for (int i = 0; i < CHANNEL_COUNT; i++)
    {
        float b = clamp01(g_state.outputLevels[i]);
        float p = 0.0f;
        if (b <= 0.1f)
        {
            p = g_state.p10[i] * (b / 0.1f);
        }
        else if (b <= 0.5f)
        {
            float t = (b - 0.1f) / 0.4f;
            p = g_state.p10[i] + (g_state.p50[i] - g_state.p10[i]) * t;
        }
        else
        {
            float t = (b - 0.5f) / 0.5f;
            p = g_state.p50[i] + (g_state.p100[i] - g_state.p50[i]) * t;
        }
        total += p;
    }
    return total;
}

void logHttpEvent(const String &)
{
    // Implementacja jest po stronie web_server_handler.
}

// 2026-09-07: esp_wifi_set_max_tx_power() (wywolanie ESP-IDF z pominieciem
// Arduino) podejrzewany o psucie inicjalizacji radia STA - od czasu jego
// wprowadzenia sta_mac zawsze wraca zerami i scanNetworks() zawsze 0, nawet
// gdy AP dziala normalnie z dobrym sygnalem. Cofniete na bezpieczne, dobrze
// przetestowane API Arduino, zeby to zweryfikowac - kosztem ~2dB (18dBm
// zamiast prawdziwych 20dBm), ale bez ryzyka psucia calego STA.
void setMaxWifiTxPower()
{
    WiFi.setTxPower(WIFI_POWER_19_5dBm);
}

void setOE(bool disabled)
{
    digitalWrite(kPinOe, disabled ? HIGH : LOW);
}

// Ponizej ok. 0.5-1% wypelnienia impuls PWM jest za krotki, zeby sterownik LED
// przelaczyl sie czysto - to widac jako migotanie przy przejsciu przez okolice
// zera (wschod/zachod harmonogramu). Odpowiednik ESPHome min_power+zero_means_zero:
// logiczne 0 to fizyczne 0, a kazda wartosc >0 od razu "przeskakuje" powyzej tej
// strefy zamiast przez nia plynnie przechodzic.
constexpr float kMinPwmFloor = 0.01f;

// Okablowanie sterownika LED: CH1 (index 0) jest napędzany wprost, ale CH2-CH11
// (index 1-10) są elektrycznie odwrócone (tranzystory sterujące) - oryginalny
// oswietlenie/esphome/main.yaml deklaruje to jako `inverted: true` dla
// pwm_channel_1..pwm_channel_10, a pwm_channel_0 (CH1) i kanał wentylatora
// (kPcaTempFanChannel) zostają bez inwersji. Rejestr PCA9685 = 0 dla
// odwróconego kanału oznacza PEŁNĄ jasność, nie "wyłączony" - stąd zarówno
// odwrotne ściemnianie na CH2-CH11, jak i błąd bezpieczeństwa gdzie zapis
// zera przy braku WiFi zapalał te kanały na pełną moc zamiast je gasić.
constexpr bool kChannelInverted[CHANNEL_COUNT] = {
    false, // CH1
    true, true, true, true, true, true, true, true, true, true // CH2..CH11
};

void setChannelOutput(int chIdx, float level)
{
    if (chIdx < 0 || chIdx >= CHANNEL_COUNT)
        return;
    float l = clamp01(level);
    float driven = (l <= 0.0f) ? 0.0f : (kMinPwmFloor + (1.0f - kMinPwmFloor) * l);
    if (kChannelInverted[chIdx])
        driven = 1.0f - driven;
    uint16_t pwm = (uint16_t)roundf(driven * 4095.0f);
    g_state.outputLevels[chIdx] = l;
    g_pca.setPWM(chIdx, 0, pwm);
}

// Rozpoczyna plynne przejscie wyjscia kanalu do nowego poziomu (np. po recznej
// zmianie suwakiem). durationS<=0 = natychmiast (bez rampy). toLevel jest w
// przestrzeni "po globalBrightness", czyli tej samej co g_state.outputLevels.
void beginChannelTransition(int chIdx, float toLevelOutput, float durationS)
{
    if (chIdx < 0 || chIdx >= CHANNEL_COUNT)
        return;
    toLevelOutput = clamp01(toLevelOutput);
    if (durationS <= 0.0f)
    {
        g_channelTransition[chIdx].active = false;
        setChannelOutput(chIdx, toLevelOutput);
        return;
    }
    g_channelTransition[chIdx].active = true;
    g_channelTransition[chIdx].fromLevel = g_state.outputLevels[chIdx];
    g_channelTransition[chIdx].toLevel = toLevelOutput;
    g_channelTransition[chIdx].startMs = millis();
    g_channelTransition[chIdx].durationMs = (uint32_t)(durationS * 1000.0f);
}

void serviceChannelTransitions()
{
    uint32_t now = millis();
    for (int i = 0; i < CHANNEL_COUNT; i++)
    {
        if (!g_channelTransition[i].active)
            continue;
        uint32_t elapsed = now - g_channelTransition[i].startMs;
        if (elapsed >= g_channelTransition[i].durationMs)
        {
            setChannelOutput(i, g_channelTransition[i].toLevel);
            g_channelTransition[i].active = false;
            continue;
        }
        float frac = (float)elapsed / (float)g_channelTransition[i].durationMs;
        float level = g_channelTransition[i].fromLevel +
                      (g_channelTransition[i].toLevel - g_channelTransition[i].fromLevel) * frac;
        setChannelOutput(i, level);
    }
}

void setCoverFanOutput(float level)
{
    float l = clamp01(level);
    uint8_t duty = (uint8_t)roundf(l * 255.0f);
    analogWrite(kPinCoverFan, duty);
}

void setTempFanOutput(bool on)
{
    g_pca.setPWM(kPcaTempFanChannel, 0, on ? 4095 : 0);
}

void saveConfigNow()
{
    ConfigManager::save();
}

void updateMoonPhase()
{
    struct tm ti;
    if (!getLocalTime(&ti, 50))
        return;
    int ym = (ti.tm_year + 1900) * 100 + (ti.tm_mon + 1);
    if (g_state.moon.lastSyncYm == ym)
        return;

    int d = ti.tm_mday;
    float angle = ((float)(d - 1) / 29.53f) * (float)M_PI;
    float phase = fabsf(sinf(angle));
    g_state.moon.phase = phase;
    g_state.moon.lastSyncYm = ym;

    float daylight = 720.0f + 120.0f * sinf((phase - 0.5f) * 6.28318f);
    int rise = clampInt((int)roundf(720.0f - daylight / 2.0f), 0, MINUTES_PER_DAY - 1);
    int set = clampInt((int)roundf(720.0f + daylight / 2.0f), 0, MINUTES_PER_DAY - 1);
    g_state.moon.riseMin = rise;
    g_state.moon.setMin = set;
}

void applyScheduleNow(float rampSeconds)
{
    int nowMin = currentMinuteOfDay();

    // Bez choc jednej udanej synchronizacji NTP od startu nowMin bylby liczony
    // z uptime'u (fikcyjna godzina) - moglby przypadkiem "trafic" w okno
    // harmonogramu jakiegos kanalu i zapalic go na pelnej jasnosci mimo ze
    // naprawde jest np. noc. Dopoki prawdziwy czas nie jest znany, automatyka
    // nic nie zmienia (kanaly zostaja tam gdzie je ustawil boot: patrz setup()).
    // Reczne sterowanie (suwaki) dziala normalnie - nie przechodzi przez ta funkcje.
    if (!g_timeEverSynced)
        return;

    uint32_t nowMs = millis();

    struct tm ti;
    int nowSecOfDay = nowMin * 60;
    if (getLocalTime(&ti, 5))
        nowSecOfDay = ti.tm_hour * 3600 + ti.tm_min * 60 + ti.tm_sec;

    uint16_t activeMask = 0;
    g_state.moon.active = 0;

    for (int i = 0; i < CHANNEL_COUNT; i++)
    {
        // Kanal z aktywnym plynnym przejsciem (np. po ruszeniu suwakiem) jest
        // obslugiwany przez serviceChannelTransitions() - harmonogram by co
        // sekunde przerywal je skokiem do docelowej wartosci.
        if (g_channelTransition[i].active)
            continue;

        bool manualActive = g_state.channels[i].manualOverrideMs > 0 &&
                            (nowMs - g_state.channels[i].manualOverrideMs) < kOverrideWindowMs;

        float target = 0.0f;

        if (manualActive)
        {
            target = g_state.channels[i].brightness;
        }
        else
        {
            bool on = inWindow(nowMin, g_state.channels[i].autoOn, g_state.channels[i].autoOff);
            if (on)
            {
                activeMask |= (uint16_t)(1 << i);
                target = g_state.channels[i].brightness;

                int trSec = g_state.channels[i].transitionMin * 60;
                if (trSec > 0)
                {
                    int onSec = g_state.channels[i].autoOn * 60;
                    int offSec = g_state.channels[i].autoOff * 60;
                    int sinceOnSec = (nowSecOfDay >= onSec)
                                         ? (nowSecOfDay - onSec)
                                         : (86400 - onSec + nowSecOfDay);
                    int toOffSec = (offSec >= nowSecOfDay)
                                       ? (offSec - nowSecOfDay)
                                       : (86400 - nowSecOfDay + offSec);
                    float fadeFactor = 1.0f;
                    if (sinceOnSec < trSec)
                        fadeFactor = (float)sinceOnSec / (float)trSec;
                    else if (toOffSec <= trSec)
                        fadeFactor = (float)toOffSec / (float)trSec;
                    target = clamp01(target * fadeFactor);
                }
            }
        }

        if (!manualActive && g_state.moon.enabled && inWindow(nowMin, g_state.moon.nightStart, g_state.moon.nightEnd))
        {
            if ((g_state.moon.mask & (1 << i)) != 0)
            {
                float m = (g_state.moon.intensity / 100.0f) * g_state.moon.phase;
                target = max(target, clamp01(m));
                g_state.moon.active = 1;
            }
        }

        // Burza: krótki wzrost jasności (błysk), a nie przyciemnienie - odwrotnie niż chmury.
        if (!manualActive && g_state.storm.active && (g_state.storm.mask & (1 << i)))
        {
            target = clamp01(target + g_state.storm.intensity / 100.0f);
        }
        if (!manualActive && g_state.clouds.active && (g_state.clouds.mask & (1 << i)))
        {
            float f = clamp01(1.0f - g_state.clouds.intensity / 100.0f);
            target *= f;
        }

        float finalLevel = target * g_state.globalBrightness;
        if (rampSeconds > 0.0f)
            beginChannelTransition(i, finalLevel, rampSeconds);
        else
            setChannelOutput(i, finalLevel);
    }

    g_state.scheduleActiveMask = activeMask;
}

void requestManualApply(bool immediate)
{
    if (immediate)
    {
        applyScheduleNow();
    }
}

void setAllOffNow()
{
    g_state.globalBrightness = 0.0f;
    applyScheduleNow();
}

void setAllOnNow()
{
    g_state.globalBrightness = 1.0f;
    applyScheduleNow();
}

namespace
{

    void applyOutputsForCurrentState()
    {
        applyScheduleNow();
        setCoverFanOutput(g_state.coverFanLevel);
    }

    void updateFanFromTemperature()
    {
        if (!isfinite(g_state.temperatureC))
            return;
        bool currentOn = g_state.fanCurrentLevel > 0;
        bool shouldBeOn = currentOn
                              ? (g_state.temperatureC >= (g_state.fanTempThreshold - 1.0f))
                              : (g_state.temperatureC >= g_state.fanTempThreshold);
        if (shouldBeOn != currentOn)
        {
            g_state.fanCurrentLevel = shouldBeOn ? 100 : 0;
            setTempFanOutput(shouldBeOn);
        }
    }

    void updateCoverFanCycle()
    {
        if (!g_state.coverFanCycleEnabled)
        {
            setCoverFanOutput(g_state.coverFanLevel);
            return;
        }

        if (millis() - g_lastCoverCycleMs < 60000UL)
            return;
        g_lastCoverCycleMs = millis();

        // Pierwsze uruchomienie po restarcie z aktywnym cyklem: remaining nie jest
        // zapisywane w configu, więc startuje jako -1 (sentinel) i musi zainicjować
        // pełną fazę ON zamiast od razu przechodzić do OFF.
        if (g_state.coverFanCycleRemaining < 0)
        {
            g_state.coverFanCyclePhase = 1;
            g_state.coverFanCycleRemaining = g_state.coverFanOnMin;
            setCoverFanOutput(g_state.coverFanLevel);
            return;
        }

        if (g_state.coverFanCycleRemaining <= 0)
        {
            if (g_state.coverFanCyclePhase == 1)
            {
                g_state.coverFanCyclePhase = 0;
                g_state.coverFanCycleRemaining = g_state.coverFanOffMin;
                setCoverFanOutput(0.0f);
            }
            else
            {
                g_state.coverFanCyclePhase = 1;
                g_state.coverFanCycleRemaining = g_state.coverFanOnMin;
                setCoverFanOutput(g_state.coverFanLevel);
            }
        }
        else
        {
            g_state.coverFanCycleRemaining--;
        }
    }

    bool connectSta(uint32_t timeoutMs)
    {
        if (!g_wifi.configured || g_wifi.ssid.isEmpty())
            return false;

        // ESPHome's own WiFi component retries association indefinitely with
        // backoff; a single attempt here can fail on marginal signal where a
        // second/third would succeed (confirmed on the production lamp: same
        // credentials, same physical spot, worked fine under ESPHome but a
        // single 15s attempt here kept losing to AP fallback). Retry a few
        // times before the caller gives up and falls back to its own AP.
        constexpr int kMaxAttempts = 4;
        for (int attempt = 0; attempt < kMaxAttempts; attempt++)
        {
            // 2026-09-07: WiFi.status() po nieudanych probach zwracal 254 -
            // niepoprawna wartosc wl_status_t (to bity w event-groupie FreeRTOS,
            // 254 wyglada na uszkodzony/wyscigowy stan, nie realny kod bledu).
            // Podejrzenie: zbyt szybkie disconnect+begin w petli nie daje
            // sterownikowi WiFi czasu na czyste posprzatanie miedzy probami.
            // Pelny power-cycle radia (WIFI_OFF) + dluzsza przerwa zamiast
            // samego disconnect().
            WiFi.mode(WIFI_OFF);
            delay(300);
            WiFi.mode(WIFI_STA);
            setMaxWifiTxPower(); // prawdziwe 20dBm - patrz komentarz przy definicji
            // Oryginalny oswietlenie mial jawne "power_save_mode: none" - domyslny
            // tryb oszczedzania energii radia usypia je miedzy nasluchami, co przy
            // slabym sygnale moze byc roznica miedzy "czasem sie laczy" a "nigdy".
            WiFi.setSleep(false);
            delay(500);

            if (!g_wifi.dhcp && g_wifi.staticIp.length() > 0 && g_wifi.gateway.length() > 0)
            {
                IPAddress ip;
                IPAddress gw;
                IPAddress sn;
                bool ok = ip.fromString(g_wifi.staticIp) && gw.fromString(g_wifi.gateway) &&
                          sn.fromString(g_wifi.subnet.length() ? g_wifi.subnet : "255.255.255.0");
                if (ok)
                    WiFi.config(ip, gw, sn);
            }

            WiFi.begin(g_wifi.ssid.c_str(), g_wifi.password.c_str());
            uint32_t start = millis();
            while (millis() - start < timeoutMs)
            {
                if (WiFi.status() == WL_CONNECTED)
                    return true;
                delay(250);
            }
            g_lastWifiStatus = (int)WiFi.status();
            Serial.printf("WiFi STA attempt %d/%d failed, status=%d\n", attempt + 1, kMaxAttempts, g_lastWifiStatus);
        }
        return false;
    }

    void startFallbackAp()
    {
        WiFi.mode(WIFI_AP);
        setMaxWifiTxPower();
        String ap = String("ReefLamp-Setup-") + String((uint32_t)ESP.getEfuseMac(), HEX).substring(6);
        WiFi.softAP(ap.c_str(), "reefsetup123");
    }

    // Skan zrobiony w czystym trybie STA, przed jakimkolwiek AP/polaczeniem -
    // wiarygodny odczyt sygnalu z fizycznej lokalizacji urzadzenia. Wynik trafia
    // do g_wifiScanResults/g_wifiScanCount, odczyt przez /health.
    void performBootWifiScan()
    {
        WiFi.mode(WIFI_STA);
        setMaxWifiTxPower();
        WiFi.setSleep(false); // jak "power_save_mode: none" w oryginalnym oswietlenie
        delay(150);           // czas na ustabilizowanie radia po zmianie trybu - bez
                               // tego scanNetworks() potrafil zwrocic falszywe "0 sieci"
        g_staMacAddress = WiFi.macAddress();
        int n = WiFi.scanNetworks();
        g_wifiScanCount = 0;
        for (int i = 0; i < n && g_wifiScanCount < kWifiScanMax; i++)
        {
            g_wifiScanResults[g_wifiScanCount].ssid = WiFi.SSID(i);
            g_wifiScanResults[g_wifiScanCount].rssi = WiFi.RSSI(i);
            g_wifiScanCount++;
        }
        WiFi.scanDelete();
    }

    void serviceWifiReconnect()
    {
        if (!g_wifiReconnectRequested)
            return;
        g_wifiReconnectRequested = false;

        if (connectSta(15000))
        {
            g_apMode = false;
            g_wifiConnected = true;
            MqttHandler::requestReconnect();
            return;
        }

        startFallbackAp();
        g_apMode = true;
        g_wifiConnected = false;
    }

} // namespace

void setup()
{
    Serial.begin(115200);
    delay(150);

    pinMode(kPinOe, OUTPUT);
    setOE(true); // wyjscia zablokowane od pierwszej instrukcji - patrz uzasadnienie nizej

    pinMode(kPinCoverFan, OUTPUT);
    analogWrite(kPinCoverFan, 0);

    Wire.begin(kPinSda, kPinScl);
    g_pca.begin();
    // Sprzetowe maksimum PCA9685 (25MHz / (4096 x 4)) - minimalizuje widoczne
    // migotanie przy niskim wypelnieniu, tak jak w oryginalnej konfiguracji ESPHome.
    g_pca.setPWMFreq(1525.88f);

    // PCA9685 to osobny uklad I2C - jego rejestry PWM PRZETRWAJA reset samego ESP32
    // (np. przy chwilowym brownoucie albo restarcie po awarii WiFi/NVS), wiec moga
    // wciaz trzymac jasnosc sprzed resetu (np. pelne poludnie). OE zostaje HIGH
    // (zablokowane) az do applyOutputsForCurrentState() ponizej, ktore policzy i
    // zapisze poprawne wartosci - dopiero wtedy wlaczamy fizyczne wyjscia. Bez tego
    // LEDy swiecilyby stara jasnoscia przez caly czas laczenia z WiFi (do 15s) i
    // ewentualnego DHCP/NTP - to byla przyczyna "pelnej mocy po awarii WiFi" ze
    // starego oswietlenie. UWAGA: CH2-CH11 sa sprzetowo odwrocone (patrz
    // kChannelInverted) - dla nich rejestr PCA9685 = 0 to PELNA jasnosc, nie
    // wylaczone! Trzeba isc przez setChannelOutput()/setTempFanOutput(), ktore
    // znaja inwersje, a nie pisac surowe zero bezposrednio do rejestru.
    for (int i = 0; i < CHANNEL_COUNT; i++)
        setChannelOutput(i, 0.0f);
    setTempFanOutput(false);

    g_dallas.begin();

    ConfigManager::load();

    performBootWifiScan();

    if (connectSta(15000))
    {
        g_wifiConnected = true;
        g_apMode = false;
        Serial.printf("WiFi STA connected, IP: %s\n", WiFi.localIP().toString().c_str());
        g_mqttReconnectRequested = true;

        // Dopiero PO udanym polaczeniu STA - configTime()/SNTP wywolane wczesniej
        // (przed DHCP/DNS) potrafi trwale nie zsynchronizowac zegara przez cala
        // sesje boot, bo klient SNTP w ESP-IDF nie zawsze ponawia rozwiazywanie
        // DNS po nieudanej pierwszej probie. Bez dzialajacego NTP applyScheduleNow()
        // (patrz g_timeEverSynced) nigdy nie aktualizuje wyjsc automatycznie -
        // kanaly zostaja zamrozone na wartosci sprzed utraty synchronizacji.
        // configTzTime (nie plain configTime) z pelna regula POSIX TZ zapewnia
        // poprawne automatyczne przejscie CET/CEST (Polska) zamiast staego offsetu
        // UTC, ktory przy configTime(0,0,...) powodowal godziny "wygaszania"
        // przesuniete o 2h wzgledem zegara sciennego.
        configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "pool.ntp.org", "time.nist.gov", "time.google.com");
    }
    else
    {
        startFallbackAp();
        g_apMode = true;
        g_wifiConnected = false;
        Serial.printf("Fallback AP started: %s\n", WiFi.softAPSSID().c_str());
    }

    if (MDNS.begin(kDeviceName))
    {
        MDNS.addService("http", "tcp", 80);
    }

    updateMoonPhase();
    applyOutputsForCurrentState();
    setOE(false); // dopiero teraz fizycznie wlaczamy wyjscia - z juz poprawnymi wartosciami

    WebServerHandler::begin();
    MqttHandler::begin();

    ArduinoOTA.setHostname(kDeviceName);
    ArduinoOTA.setPassword("reefsetup123");
    ArduinoOTA.onStart([]()
                       { Serial.println("OTA start: firmware"); });
    ArduinoOTA.onError([](ota_error_t error)
                       { Serial.printf("OTA error[%u]\n", error); });
    ArduinoOTA.begin();

    g_lastSchedulerMs = millis();
    g_lastEnergyMs = millis();
    g_lastTempMs = millis();
    g_lastCoverCycleMs = millis();
    g_lastConfigSaveMs = millis();
}

void loop()
{
    WebServerHandler::loop();
    serviceWifiReconnect();
    ArduinoOTA.handle();
    MqttHandler::loop();
    serviceChannelTransitions();

    uint32_t now = millis();

    if (now - g_lastSchedulerMs >= kSchedulerTickMs)
    {
        g_lastSchedulerMs = now;

        int day = currentDayMarker();
        int nowMin = currentMinuteOfDay();

        if (g_state.storm.active && g_state.storm.endMin >= 0 &&
            !inWindow(nowMin, g_state.storm.currentStartMin, g_state.storm.endMin))
        {
            g_state.storm.active = 0;
            g_state.storm.currentStartMin = -1;
            g_state.storm.endMin = -1;
        }

        if (g_state.clouds.active && g_state.clouds.endMin >= 0 &&
            !inWindow(nowMin, g_state.clouds.currentStartMin, g_state.clouds.endMin))
        {
            g_state.clouds.active = 0;
            g_state.clouds.currentStartMin = -1;
            g_state.clouds.endMin = -1;
        }

        if (g_state.storm.enabled && day != g_state.storm.lastDayMarker)
        {
            g_state.storm.lastDayMarker = day;
            g_state.storm.nextStartMin = shouldScheduleToday(g_state.storm.days)
                                             ? (int)(esp_random() % MINUTES_PER_DAY)
                                             : -1;
        }
        if (g_state.storm.enabled && !g_state.storm.active &&
            g_state.storm.nextStartMin >= 0 && nowMin == g_state.storm.nextStartMin)
        {
            g_state.storm.active = 1;
            g_state.storm.currentStartMin = nowMin;
            g_state.storm.endMin = (nowMin + g_state.storm.durationMin) % MINUTES_PER_DAY;
            g_state.storm.nextStartMin = -1;
        }

        if (g_state.clouds.enabled && day != g_state.clouds.lastDayMarker)
        {
            g_state.clouds.lastDayMarker = day;
            g_state.clouds.nextStartMin = shouldScheduleToday(g_state.clouds.days)
                                              ? (int)(esp_random() % MINUTES_PER_DAY)
                                              : -1;
        }
        if (g_state.clouds.enabled && !g_state.clouds.active &&
            g_state.clouds.nextStartMin >= 0 && nowMin == g_state.clouds.nextStartMin)
        {
            g_state.clouds.active = 1;
            g_state.clouds.currentStartMin = nowMin;
            g_state.clouds.endMin = (nowMin + g_state.clouds.durationMin) % MINUTES_PER_DAY;
            g_state.clouds.nextStartMin = -1;
        }

        applyScheduleNow();
        updateCoverFanCycle();
    }

    if (now - g_lastTempMs >= kTempTickMs)
    {
        g_lastTempMs = now;

        g_dallas.requestTemperatures();
        float t = g_dallas.getTempCByIndex(0);
        if (isfinite(t) && t > -55.0f && t < 125.0f)
        {
            g_state.temperatureC = t;
            updateFanFromTemperature();
            if (t >= g_state.emergencyTempThreshold)
            {
                setOE(true);
            }
            else
            {
                setOE(false);
            }
        }
    }

    if (now - g_lastEnergyMs >= kEnergyTickMs)
    {
        g_lastEnergyMs = now;
        float p = estimatePowerW();
        float deltaWh = p * (120.0f / 3600.0f);
        g_state.energyTotalWh += deltaWh;
        g_state.energyDailyWh += deltaWh;
        if (now - g_lastConfigSaveMs >= kConfigSaveIntervalMs)
        {
            g_lastConfigSaveMs = now;
            saveConfigNow();
        }

        struct tm ti;
        if (getLocalTime(&ti, 5))
        {
            int today = (ti.tm_year + 1900) * 1000 + ti.tm_yday;
            if (g_lastEnergyResetDay != today)
            {
                if (g_lastEnergyResetDay != -1)
                    g_state.energyDailyWh = 0.0f;
                g_lastEnergyResetDay = today;
            }
        }
    }

    delay(2);
}
