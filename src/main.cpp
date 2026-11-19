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
    // Ustawiane w chwili pierwszej synchronizacji NTP - scheduler robi wtedy jedno
    // plynne przejscie z "zegara zastepczego" na prawdziwa godzine zamiast skoku.
    bool g_timeJustSynced = false;

    // --- Zegar zastepczy (brak NTP) -----------------------------------------
    // Po zaniku pradu w domu router wstaje dluzej niz lampa - bez WiFi/NTP nie ma
    // prawdziwej godziny. Wczesniej lampa wtedy w ogole sie nie zapalala (i do tego
    // utykala na zawsze w trybie AP). Teraz, jesli czas nie zsynchronizuje sie w
    // kTimeSyncGraceMs od startu, harmonogram liczy sie od "zegara zastepczego",
    // ktory startuje w POLOWIE cyklu swiecenia (srodek okien wl/wyl kanalow) i dalej
    // plynie normalnie z millis() - lampa swieci jak w poludnie, a jesli internetu
    // nie ma dluzej, przechodzi naturalnie przez zachod i noc.
    // Okno karencji chroni przed rozbłyskiem w nocy przy zwyklym restarcie, gdy
    // WiFi jest dostepne i NTP przychodzi po kilku sekundach.
    constexpr uint32_t kTimeSyncGraceMs = 45000;
    constexpr float kBootRampS = 30.0f;     // plynne rozjasnienie po starcie
    constexpr float kTimeSyncRampS = 90.0f; // plynne przejscie zastepczy -> prawdziwy czas
    int g_virtualBaseMin = 720;
    uint32_t g_virtualBaseMs = 0;
    bool g_outputsStarted = false;

    // --- WiFi (nieblokujace) -------------------------------------------------
    // Proby polaczenia ida w loop(), lampa swieci niezaleznie od WiFi.
    enum class WifiPhase
    {
        StaConnecting,
        StaBackoff,
        StaConnected,
        ApOnly,
    };
    WifiPhase g_wifiPhase = WifiPhase::StaBackoff;
    uint32_t g_wifiPhaseMs = 0;
    uint32_t g_wifiFailSinceMs = 0;
    int g_wifiAttempt = 0;
    bool g_mdnsStarted = false;
    constexpr uint32_t kStaAttemptTimeoutMs = 20000; // jedna proba asocjacji+DHCP
    constexpr uint32_t kStaBackoffMs = 10000;        // przerwa miedzy probami
    constexpr uint32_t kApFallbackAfterMs = 3UL * 60UL * 1000UL; // po tylu min bez WiFi wlacz AP
    constexpr uint32_t kApStaRetryMs = 2UL * 60UL * 1000UL;      // w trybie AP: co tyle ponow STA

    void startStaAttempt();
    void startFallbackAp();
    void performBootWifiScan();
    void applyOutputsForCurrentState();
    void updateFanFromTemperature();
    void updateCoverFanCycle();
    void serviceWifi();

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

// Srodek cyklu swiecenia: srednia kolowa (odporna na okna przez polnoc) ze
// srodkow okien wl/wyl wszystkich kanalow ktore w ogole swieca.
static int computeMidPhotoperiodMin()
{
    float sx = 0.0f, sy = 0.0f;
    int n = 0;
    for (int i = 0; i < CHANNEL_COUNT; i++)
    {
        const ChannelState &c = g_state.channels[i];
        if (c.brightness <= 0.0f || c.autoOn == c.autoOff)
            continue;
        int len = ((c.autoOff - c.autoOn) % MINUTES_PER_DAY + MINUTES_PER_DAY) % MINUTES_PER_DAY;
        int mid = (c.autoOn + len / 2) % MINUTES_PER_DAY;
        float a = (float)mid / (float)MINUTES_PER_DAY * 2.0f * (float)M_PI;
        sx += cosf(a);
        sy += sinf(a);
        n++;
    }
    if (n == 0 || (fabsf(sx) < 1e-3f && fabsf(sy) < 1e-3f))
        return 720;
    float a = atan2f(sy, sx);
    if (a < 0.0f)
        a += 2.0f * (float)M_PI;
    return ((int)lroundf(a / (2.0f * (float)M_PI) * MINUTES_PER_DAY)) % MINUTES_PER_DAY;
}

static void initVirtualClock()
{
    g_virtualBaseMin = computeMidPhotoperiodMin();
    g_virtualBaseMs = millis();
    Serial.printf("Zegar zastepczy: start o %s (polowa cyklu swiecenia)\n",
                  minToHHMM(g_virtualBaseMin).c_str());
}

static int virtualSecondOfDay()
{
    uint32_t elapsedSec = (millis() - g_virtualBaseMs) / 1000UL;
    return (int)(((uint32_t)g_virtualBaseMin * 60UL + elapsedSec) % 86400UL);
}

int currentMinuteOfDay()
{
    struct tm ti;
    if (getLocalTime(&ti, 5))
    {
        if (!g_timeEverSynced)
        {
            g_timeEverSynced = true;
            g_timeJustSynced = true;
        }
        return ti.tm_hour * 60 + ti.tm_min;
    }
    // Brak NTP: zegar zastepczy (patrz kTimeSyncGraceMs).
    return virtualSecondOfDay() / 60;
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

    // Bez NTP przez pierwsze kTimeSyncGraceMs od startu wyjscia zostaja wygaszone
    // (czekamy na prawdziwa godzine - przy dzialajacym WiFi to kilka sekund i nie
    // chcemy w nocy rozblysku). Po tym czasie harmonogram rusza z zegara
    // zastepczego (polowa cyklu swiecenia) - lampa MUSI swiecic nawet bez WiFi.
    if (!g_timeEverSynced && millis() < kTimeSyncGraceMs)
        return;

    // Pierwsze faktyczne zapalenie po starcie - zawsze plynnie, nie skokiem.
    if (!g_outputsStarted)
    {
        g_outputsStarted = true;
        if (rampSeconds < kBootRampS)
            rampSeconds = kBootRampS;
        Serial.printf("Start wyjsc: %s\n", g_timeEverSynced ? "czas NTP" : "zegar zastepczy (brak NTP)");
    }

    uint32_t nowMs = millis();

    struct tm ti;
    int nowSecOfDay = nowMin * 60;
    if (g_timeEverSynced)
    {
        if (getLocalTime(&ti, 5))
            nowSecOfDay = ti.tm_hour * 3600 + ti.tm_min * 60 + ti.tm_sec;
    }
    else
    {
        nowSecOfDay = virtualSecondOfDay();
    }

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

// Oryginalny oswietlenie (simple_http.h /api/all_on) ustawial manualny
// override na WSZYSTKICH kanalach (record_manual_channel_event(0, ...)), nie
// tylko globalBrightness - port tego nie mial, wiec "Wlacz wszystkie" poza
// oknem harmonogramu (np. rano) swiecilo tylko do najblizszego ticku
// scheduler'a (do 1s), ktory od razu przeliczal target z powrotem na 0 z
// harmonogramu. Ustawienie manualOverrideMs sprawia ze applyScheduleNow()
// uzywa channels[i].brightness zamiast okna wl/wyl przez nastepne 10 min,
// dokladnie jak przy recznym set_channel na pojedynczym kanale.
void setAllOffNow()
{
    uint32_t now = millis();
    for (int i = 0; i < CHANNEL_COUNT; i++)
        g_state.channels[i].manualOverrideMs = now;
    g_state.globalBrightness = 0.0f;
    applyScheduleNow();
}

void setAllOnNow()
{
    uint32_t now = millis();
    for (int i = 0; i < CHANNEL_COUNT; i++)
        g_state.channels[i].manualOverrideMs = now;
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

    // Jedna NIEBLOKUJACA proba polaczenia STA - wynik sprawdza serviceWifi().
    void startStaAttempt()
    {
        g_wifiAttempt++;
        g_apMode = false;
        g_wifiConnected = false;
        // 2026-09-07: pelny power-cycle radia (WIFI_OFF) + przerwa zamiast samego
        // disconnect() - zbyt szybkie disconnect+begin dawalo uszkodzony status 254.
        WiFi.mode(WIFI_OFF);
        delay(300);
        WiFi.mode(WIFI_STA);
        setMaxWifiTxPower();
        // Oryginalny oswietlenie mial jawne "power_save_mode: none".
        WiFi.setSleep(false);
        WiFi.setAutoReconnect(true);
        delay(200);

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
        g_wifiPhase = WifiPhase::StaConnecting;
        g_wifiPhaseMs = millis();
        Serial.printf("WiFi STA: proba %d\n", g_wifiAttempt);
    }

    void onStaConnected()
    {
        g_wifiPhase = WifiPhase::StaConnected;
        g_wifiPhaseMs = millis();
        g_wifiConnected = true;
        g_apMode = false;
        g_wifiAttempt = 0;
        g_lastWifiStatus = (int)WL_CONNECTED;
        Serial.printf("WiFi STA connected, IP: %s\n", WiFi.localIP().toString().c_str());

        // Po KAZDYM polaczeniu (nie tylko na starcie) - SNTP wywolane przed
        // DHCP/DNS potrafi trwale nie zsynchronizowac zegara, a wczesniej po
        // pozniejszym polaczeniu (np. router wstal po lampie) NTP w ogole nie byl
        // uruchamiany. configTzTime z regula POSIX TZ = poprawne CET/CEST.
        configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "pool.ntp.org", "time.nist.gov", "time.google.com");

        if (g_mdnsStarted)
            MDNS.end();
        g_mdnsStarted = MDNS.begin(kDeviceName);
        if (g_mdnsStarted)
        {
            MDNS.addService("http", "tcp", 80);
            MDNS.enableArduino(3232, true);
        }

        MqttHandler::requestReconnect();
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

    void enterApMode()
    {
        startFallbackAp();
        g_apMode = true;
        g_wifiConnected = false;
        g_wifiPhase = WifiPhase::ApOnly;
        g_wifiPhaseMs = millis();
        Serial.printf("Fallback AP started: %s\n", WiFi.softAPSSID().c_str());
    }

    // Maszyna stanow WiFi wolana z loop() - nigdy nie blokuje na dlugo, wiec
    // harmonogram/przejscia swiatla dzialaja niezaleznie od stanu sieci.
    //  - brak WiFi: proba co ~30s (20s proba + 10s przerwy),
    //  - po kApFallbackAfterMs bez WiFi: AP do konfiguracji, ale co kApStaRetryMs
    //    kolejna proba STA (o ile nikt nie jest akurat podlaczony do AP),
    //  - utrata polaczenia: najpierw auto-reconnect, potem ten sam cykl.
    void serviceWifi()
    {
        uint32_t now = millis();
        bool configured = g_wifi.configured && !g_wifi.ssid.isEmpty();

        if (g_wifiReconnectRequested)
        {
            g_wifiReconnectRequested = false;
            g_wifiFailSinceMs = now;
            g_wifiAttempt = 0;
            if (configured)
                startStaAttempt();
            else
                enterApMode();
            return;
        }

        switch (g_wifiPhase)
        {
        case WifiPhase::StaConnecting:
            if (WiFi.status() == WL_CONNECTED)
            {
                onStaConnected();
            }
            else if (now - g_wifiPhaseMs >= kStaAttemptTimeoutMs)
            {
                g_lastWifiStatus = (int)WiFi.status();
                Serial.printf("WiFi STA: proba %d nieudana, status=%d\n", g_wifiAttempt, g_lastWifiStatus);
                if (now - g_wifiFailSinceMs >= kApFallbackAfterMs)
                {
                    enterApMode();
                }
                else
                {
                    g_wifiPhase = WifiPhase::StaBackoff;
                    g_wifiPhaseMs = now;
                }
            }
            break;

        case WifiPhase::StaBackoff:
            if (!configured)
            {
                enterApMode();
            }
            else if (WiFi.status() == WL_CONNECTED)
            {
                onStaConnected();
            }
            else if (now - g_wifiPhaseMs >= kStaBackoffMs)
            {
                startStaAttempt();
            }
            break;

        case WifiPhase::StaConnected:
            if (WiFi.status() != WL_CONNECTED)
            {
                Serial.println("WiFi STA: utrata polaczenia");
                g_wifiConnected = false;
                g_wifiFailSinceMs = now;
                // Daj najpierw szanse wbudowanemu auto-reconnect.
                g_wifiPhase = WifiPhase::StaConnecting;
                g_wifiPhaseMs = now;
            }
            break;

        case WifiPhase::ApOnly:
            if (configured && now - g_wifiPhaseMs >= kApStaRetryMs)
            {
                if (WiFi.softAPgetStationNum() > 0)
                    g_wifiPhaseMs = now; // ktos konfiguruje przez AP - nie zrywaj
                else
                    startStaAttempt();
            }
            break;
        }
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
    // zapisze poprawne wartosci (0, a potem plynne rozjasnienie z harmonogramu) -
    // dopiero wtedy wlaczamy fizyczne wyjscia. Bez tego LEDy swiecilyby stara
    // jasnoscia az do pierwszego przeliczenia harmonogramu - to byla przyczyna "pelnej mocy po awarii WiFi" ze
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

    // WiFi NIE blokuje startu - polaczenie (i ewentualny AP) obsluguje serviceWifi()
    // w loop(). Wczesniej setup() czekal tu do ~60s, a po porazce lampa na stale
    // zostawala w trybie AP bez NTP, czyli ciemna - typowo po zaniku pradu, gdy
    // router wstaje wolniej niz lampa.
    initVirtualClock();
    g_wifiFailSinceMs = millis();
    if (g_wifi.configured && !g_wifi.ssid.isEmpty())
        startStaAttempt();
    else
        enterApMode();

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
    serviceWifi();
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

        if (g_timeJustSynced)
        {
            g_timeJustSynced = false;
            Serial.println("NTP zsynchronizowany - plynne przejscie na prawdziwa godzine");
            applyScheduleNow(kTimeSyncRampS);
        }
        else
        {
            applyScheduleNow();
        }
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
