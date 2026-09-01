#include "config_manager.h"

#include <LittleFS.h>
#include <ArduinoJson.h>

#include "app_context.h"

// namespace
//{

constexpr const char *kConfigPath = "/config.json";

//} // namespace

namespace ConfigManager
{

    int clampInt(int x, int lo, int hi)
    {
        if (x < lo)
            return lo;
        if (x > hi)
            return hi;
        return x;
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

    bool begin()
    {
        return true;
    }

    void setDefaults(DeviceState &state, WiFiConfig &wifi)
    {
        for (int i = 0; i < GROUP_COUNT; i++)
        {
            state.groups[i].name = String("Grupa ") + String(i + 1);
            state.groups[i].mask = 0;
            state.groups[i].brightness = 0;
            state.groups[i].onMin = 360;
            state.groups[i].offMin = 1080;
            state.groups[i].transitionMin = 30;
        }

        wifi.configured = false;
        wifi.ssid = "";
        wifi.password = "";
        wifi.dhcp = true;
        wifi.staticIp = "";
        wifi.gateway = "";
        wifi.subnet = "255.255.255.0";
    }

    bool load()
    {
        DeviceState &state = g_state;
        WiFiConfig &wifi = g_wifi;
        MqttConfig &mqtt = g_mqtt;
        setDefaults(state, wifi);

        mqtt.enabled = false;
        mqtt.host = "";
        mqtt.port = 1883;
        mqtt.user = "";
        mqtt.password = "";
        mqtt.topic = "reef/lamp";

        if (!LittleFS.exists(kConfigPath))
            return true;

        File f = LittleFS.open(kConfigPath, "r");
        if (!f)
            return false;

        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, f);
        f.close();
        if (err)
            return false;

        state.globalBrightness = clamp01((float)(doc["global_brightness"] | 1.0f));
        state.fanTempThreshold = doc["fan_temp_threshold"] | 35.0f;
        state.emergencyTempThreshold = doc["emergency_temp_threshold"] | 75.0f;
        state.energyDailyWh = doc["energy_daily_wh"] | 0.0f;
        state.energyTotalWh = doc["energy_total_wh"] | 0.0f;
        state.idlePowerW = doc["idle_power_w"] | 11.0f;

        JsonArray chArr = doc["channels"].as<JsonArray>();
        for (int i = 0; i < CHANNEL_COUNT && i < (int)chArr.size(); i++)
        {
            JsonObject c = chArr[i];
            state.channels[i].brightness = clamp01((float)(c["b"] | 0.0f));
            state.channels[i].autoOn = clampInt((int)(c["on"] | 360), 0, MINUTES_PER_DAY - 1);
            state.channels[i].autoOff = clampInt((int)(c["off"] | 1080), 0, MINUTES_PER_DAY - 1);
            state.channels[i].transitionMin = clampInt((int)(c["tr"] | 30), 0, 180);
            state.p10[i] = (float)(c["p10"] | state.p10[i]);
            state.p50[i] = (float)(c["p50"] | state.p50[i]);
            state.p100[i] = (float)(c["p100"] | state.p100[i]);
        }

        JsonArray groups = doc["groups"].as<JsonArray>();
        for (int i = 0; i < GROUP_COUNT && i < (int)groups.size(); i++)
        {
            JsonObject gr = groups[i];
            state.groups[i].name = (const char *)(gr["name"] | state.groups[i].name.c_str());
            state.groups[i].mask = gr["mask"] | 0;
            state.groups[i].brightness = gr["brightness"] | 0;
            state.groups[i].onMin = gr["on"] | 360;
            state.groups[i].offMin = gr["off"] | 1080;
            state.groups[i].transitionMin = gr["tr"] | 30;
        }

        JsonObject moon = doc["moon"].as<JsonObject>();
        if (!moon.isNull())
        {
            state.moon.enabled = moon["enabled"] | state.moon.enabled;
            state.moon.intensity = moon["intensity"] | state.moon.intensity;
            state.moon.mask = moon["mask"] | state.moon.mask;
            state.moon.nightStart = moon["night_start"] | state.moon.nightStart;
            state.moon.nightEnd = moon["night_end"] | state.moon.nightEnd;
            state.moon.transitionSec = moon["transition"] | state.moon.transitionSec;
            state.moon.phase = moon["phase"] | state.moon.phase;
            state.moon.lastSyncYm = moon["last_sync"] | state.moon.lastSyncYm;
            state.moon.riseMin = moon["rise_min"] | state.moon.riseMin;
            state.moon.setMin = moon["set_min"] | state.moon.setMin;
        }

        JsonObject storm = doc["storm"].as<JsonObject>();
        if (!storm.isNull())
        {
            state.storm.enabled = storm["enabled"] | state.storm.enabled;
            state.storm.intensity = storm["intensity"] | state.storm.intensity;
            state.storm.days = storm["days"] | state.storm.days;
            state.storm.durationMin = storm["duration"] | state.storm.durationMin;
            state.storm.randomMode = storm["random"] | state.storm.randomMode;
            state.storm.mask = storm["mask"] | state.storm.mask;
            state.storm.transitionSec = storm["transition"] | state.storm.transitionSec;
        }

        JsonObject clouds = doc["clouds"].as<JsonObject>();
        if (!clouds.isNull())
        {
            state.clouds.enabled = clouds["enabled"] | state.clouds.enabled;
            state.clouds.intensity = clouds["intensity"] | state.clouds.intensity;
            state.clouds.days = clouds["days"] | state.clouds.days;
            state.clouds.durationMin = clouds["duration"] | state.clouds.durationMin;
            state.clouds.randomMode = clouds["random"] | state.clouds.randomMode;
            state.clouds.mask = clouds["mask"] | state.clouds.mask;
            state.clouds.transitionSec = clouds["transition"] | state.clouds.transitionSec;
        }

        JsonObject cover = doc["cover_fan"].as<JsonObject>();
        if (!cover.isNull())
        {
            state.coverFanLevel = clamp01((float)(cover["level"] | state.coverFanLevel));
            state.coverFanCycleEnabled = cover["cycle_enabled"] | state.coverFanCycleEnabled;
            state.coverFanOnMin = clampInt((int)(cover["on_min"] | state.coverFanOnMin), 1, 60);
            state.coverFanOffMin = clampInt((int)(cover["off_min"] | state.coverFanOffMin), 1, 60);
        }

        JsonObject wifiObj = doc["wifi"].as<JsonObject>();
        if (!wifiObj.isNull())
        {
            wifi.configured = wifiObj["configured"] | false;
            wifi.ssid = (const char *)(wifiObj["ssid"] | "");
            wifi.password = (const char *)(wifiObj["password"] | "");
            wifi.dhcp = wifiObj["dhcp"] | true;
            wifi.staticIp = (const char *)(wifiObj["static_ip"] | "");
            wifi.gateway = (const char *)(wifiObj["gateway"] | "");
            wifi.subnet = (const char *)(wifiObj["subnet"] | "255.255.255.0");
        }

        JsonObject mqttObj = doc["mqtt"].as<JsonObject>();
        if (!mqttObj.isNull())
        {
            mqtt.enabled = mqttObj["enabled"] | false;
            mqtt.host = (const char *)(mqttObj["host"] | "");
            mqtt.port = clampInt((int)(mqttObj["port"] | 1883), 1, 65535);
            mqtt.user = (const char *)(mqttObj["user"] | "");
            mqtt.password = (const char *)(mqttObj["password"] | "");
            mqtt.topic = (const char *)(mqttObj["topic"] | "reef/lamp");
        }

        return true;
    }

    bool save()
    {
        const DeviceState &state = g_state;
        const WiFiConfig &wifi = g_wifi;
        const MqttConfig &mqtt = g_mqtt;
        JsonDocument doc;
        doc["global_brightness"] = state.globalBrightness;
        doc["fan_temp_threshold"] = state.fanTempThreshold;
        doc["emergency_temp_threshold"] = state.emergencyTempThreshold;
        doc["energy_daily_wh"] = state.energyDailyWh;
        doc["energy_total_wh"] = state.energyTotalWh;
        doc["idle_power_w"] = state.idlePowerW;

        JsonArray chArr = doc["channels"].to<JsonArray>();
        for (int i = 0; i < CHANNEL_COUNT; i++)
        {
            JsonObject c = chArr.add<JsonObject>();
            c["b"] = state.channels[i].brightness;
            c["on"] = state.channels[i].autoOn;
            c["off"] = state.channels[i].autoOff;
            c["tr"] = state.channels[i].transitionMin;
            c["p10"] = state.p10[i];
            c["p50"] = state.p50[i];
            c["p100"] = state.p100[i];
        }

        JsonArray groups = doc["groups"].to<JsonArray>();
        for (int i = 0; i < GROUP_COUNT; i++)
        {
            JsonObject gr = groups.add<JsonObject>();
            gr["name"] = state.groups[i].name;
            gr["mask"] = state.groups[i].mask;
            gr["brightness"] = state.groups[i].brightness;
            gr["on"] = state.groups[i].onMin;
            gr["off"] = state.groups[i].offMin;
            gr["tr"] = state.groups[i].transitionMin;
        }

        JsonObject moon = doc["moon"].to<JsonObject>();
        moon["enabled"] = state.moon.enabled;
        moon["intensity"] = state.moon.intensity;
        moon["mask"] = state.moon.mask;
        moon["night_start"] = state.moon.nightStart;
        moon["night_end"] = state.moon.nightEnd;
        moon["transition"] = state.moon.transitionSec;
        moon["phase"] = state.moon.phase;
        moon["last_sync"] = state.moon.lastSyncYm;
        moon["rise_min"] = state.moon.riseMin;
        moon["set_min"] = state.moon.setMin;

        JsonObject storm = doc["storm"].to<JsonObject>();
        storm["enabled"] = state.storm.enabled;
        storm["intensity"] = state.storm.intensity;
        storm["days"] = state.storm.days;
        storm["duration"] = state.storm.durationMin;
        storm["random"] = state.storm.randomMode;
        storm["mask"] = state.storm.mask;
        storm["transition"] = state.storm.transitionSec;

        JsonObject clouds = doc["clouds"].to<JsonObject>();
        clouds["enabled"] = state.clouds.enabled;
        clouds["intensity"] = state.clouds.intensity;
        clouds["days"] = state.clouds.days;
        clouds["duration"] = state.clouds.durationMin;
        clouds["random"] = state.clouds.randomMode;
        clouds["mask"] = state.clouds.mask;
        clouds["transition"] = state.clouds.transitionSec;

        JsonObject cover = doc["cover_fan"].to<JsonObject>();
        cover["level"] = state.coverFanLevel;
        cover["cycle_enabled"] = state.coverFanCycleEnabled;
        cover["on_min"] = state.coverFanOnMin;
        cover["off_min"] = state.coverFanOffMin;

        JsonObject wifiObj = doc["wifi"].to<JsonObject>();
        wifiObj["configured"] = wifi.configured;
        wifiObj["ssid"] = wifi.ssid;
        wifiObj["password"] = wifi.password;
        wifiObj["dhcp"] = wifi.dhcp;
        wifiObj["static_ip"] = wifi.staticIp;
        wifiObj["gateway"] = wifi.gateway;
        wifiObj["subnet"] = wifi.subnet;

        JsonObject mqttObj = doc["mqtt"].to<JsonObject>();
        mqttObj["enabled"] = mqtt.enabled;
        mqttObj["host"] = mqtt.host;
        mqttObj["port"] = mqtt.port;
        mqttObj["user"] = mqtt.user;
        mqttObj["password"] = mqtt.password;
        mqttObj["topic"] = mqtt.topic;

        File f = LittleFS.open(kConfigPath, "w");
        if (!f)
            return false;
        serializeJson(doc, f);
        f.close();
        return true;
    }

    void setWifiConfig(const WiFiConfig &cfg)
    {
        g_wifi = cfg;
    }

    WiFiConfig get_wifi_config()
    {
        return g_wifi;
    }

    bool factory_reset()
    {
        if (LittleFS.exists(kConfigPath))
        {
            LittleFS.remove(kConfigPath);
        }
        return true;
    }

} // namespace ConfigManager
