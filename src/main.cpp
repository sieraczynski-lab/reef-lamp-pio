#include <Arduino.h>
#include <Adafruit_PWMServoDriver.h>
#include <ArduinoOTA.h>
#include <DallasTemperature.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <OneWire.h>
#include <WiFi.h>
#include <Wire.h>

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

    Adafruit_PWMServoDriver g_pca(kPcaAddress);
    OneWire g_oneWire(kPinOneWire);
    DallasTemperature g_dallas(&g_oneWire);

    uint32_t g_lastSchedulerMs = 0;
    uint32_t g_lastEnergyMs = 0;
    uint32_t g_lastTempMs = 0;
    uint32_t g_lastCoverCycleMs = 0;
    int g_lastEnergyResetDay = -1;

    bool connectSta(uint32_t timeoutMs);
    void startFallbackAp();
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
        return ti.tm_hour * 60 + ti.tm_min;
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

void setOE(bool disabled)
{
    digitalWrite(kPinOe, disabled ? HIGH : LOW);
}

void setChannelOutput(int chIdx, float level)
{
    if (chIdx < 0 || chIdx >= CHANNEL_COUNT)
        return;
    float l = clamp01(level);
    uint16_t pwm = (uint16_t)roundf(l * 4095.0f);
    g_state.outputLevels[chIdx] = l;
    g_pca.setPWM(chIdx, 0, pwm);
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

void applyScheduleNow()
{
    int nowMin = currentMinuteOfDay();
    uint32_t nowMs = millis();

    struct tm ti;
    int nowSecOfDay = nowMin * 60;
    if (getLocalTime(&ti, 5))
        nowSecOfDay = ti.tm_hour * 3600 + ti.tm_min * 60 + ti.tm_sec;

    uint16_t activeMask = 0;
    g_state.moon.active = 0;

    for (int i = 0; i < CHANNEL_COUNT; i++)
    {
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

        setChannelOutput(i, target * g_state.globalBrightness);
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

        WiFi.mode(WIFI_STA);
        WiFi.disconnect(true, true);
        delay(150);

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
        return false;
    }

    void startFallbackAp()
    {
        WiFi.mode(WIFI_AP);
        String ap = String("ReefLamp-Setup-") + String((uint32_t)ESP.getEfuseMac(), HEX).substring(6);
        WiFi.softAP(ap.c_str(), "reefsetup123");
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
    setOE(false);

    pinMode(kPinCoverFan, OUTPUT);
    analogWrite(kPinCoverFan, 0);

    Wire.begin(kPinSda, kPinScl);
    g_pca.begin();
    g_pca.setPWMFreq(1000);

    g_dallas.begin();

    if (!LittleFS.begin(true))
    {
        Serial.println("LittleFS mount failed");
    }

    ConfigManager::load();

    configTime(0, 0, "pool.ntp.org", "time.nist.gov", "time.google.com");

    if (connectSta(15000))
    {
        g_wifiConnected = true;
        g_apMode = false;
        Serial.printf("WiFi STA connected, IP: %s\n", WiFi.localIP().toString().c_str());
        g_mqttReconnectRequested = true;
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

    WebServerHandler::begin();
    MqttHandler::begin();

    ArduinoOTA.setHostname(kDeviceName);
    ArduinoOTA.setPassword("reefsetup123");
    ArduinoOTA.onStart([]()
                       {
        String type = (ArduinoOTA.getCommand() == U_FLASH) ? "firmware" : "filesystem";
        Serial.println("OTA start: " + type);
        if (ArduinoOTA.getCommand() == U_SPIFFS)
            LittleFS.end(); });
    ArduinoOTA.onError([](ota_error_t error)
                       { Serial.printf("OTA error[%u]\n", error); });
    ArduinoOTA.begin();

    g_lastSchedulerMs = millis();
    g_lastEnergyMs = millis();
    g_lastTempMs = millis();
    g_lastCoverCycleMs = millis();
}

void loop()
{
    WebServerHandler::loop();
    serviceWifiReconnect();
    ArduinoOTA.handle();
    MqttHandler::loop();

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
        saveConfigNow();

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
