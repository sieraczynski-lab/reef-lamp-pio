#include "config_manager.h"

#include <Preferences.h>

#include "app_context.h"

// Caly trwaly stan (harmonogram, grupy, efekty, kalibracja, WiFi/MQTT) zyje
// w NVS - osobnej partycji od tej z firmware'em. Dzieki temu przetrwa kazde
// OTA/reflash firmware'u (panel WWW jest wbudowany w firmware, embedded_assets.h).
constexpr const char *kNvsNamespace = "cfg";

static Preferences prefs;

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
        // Rzeczywisty harmonogram skopiowany z produkcyjnej lampy (oswietlenie, ESPHome)
        // 2026-09-04, zeby fabrycznie swiezy reefLamp od razu startowal z prawdziwa
        // konfiguracja zamiast pustego harmonogramu 06:00-18:00.
        struct ChannelDefault
        {
            float brightness;
            int autoOn;
            int autoOff;
            int transitionMin;
        };
        // Jasnosci skorygowane 2026-09-04 pod mieszany reef (LPS+SPS+miekkie) -
        // patrz docs/lighting-spectrum-recommendations.md. Godziny/przejscia
        // pozostaja z oryginalnego harmonogramu produkcyjnej lampy.
        static const ChannelDefault kChannelDefaults[CHANNEL_COUNT] = {
            {0.28f, 14 * 60 + 0, 20 * 60 + 0, 90},   // CH1  Bialy - 7000K
            {0.65f, 12 * 60 + 15, 22 * 60 + 0, 120}, // CH2  Royal Blue - 450-455nm
            {0.38f, 12 * 60 + 20, 22 * 60 + 0, 120}, // CH3  Cyan - 470-475nm
            {0.65f, 12 * 60 + 25, 22 * 60 + 0, 120}, // CH4  Blue - 460-465nm
            {0.12f, 12 * 60 + 10, 22 * 60 + 0, 120}, // CH5  Deep/Far Red - ~730nm
            {0.72f, 12 * 60 + 5, 22 * 60 + 0, 120},  // CH6  Violet - 420nm
            {0.12f, 14 * 60 + 20, 19 * 60 + 40, 90}, // CH7  Green - 520-525nm
            {0.72f, 12 * 60 + 0, 22 * 60 + 0, 120},  // CH8  Purple - 400-410nm
            {0.12f, 14 * 60 + 0, 20 * 60 + 0, 90},   // CH9  Red - 620-630nm
            {0.12f, 14 * 60 + 10, 19 * 60 + 50, 90}, // CH10 Amber - 590nm
            {0.18f, 13 * 60 + 0, 21 * 60 + 0, 120},  // CH11 UV - 395-400nm
        };
        for (int i = 0; i < CHANNEL_COUNT; i++)
        {
            state.channels[i].brightness = kChannelDefaults[i].brightness;
            state.channels[i].autoOn = kChannelDefaults[i].autoOn;
            state.channels[i].autoOff = kChannelDefaults[i].autoOff;
            state.channels[i].transitionMin = kChannelDefaults[i].transitionMin;
        }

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

        prefs.begin(kNvsNamespace, true);

        state.globalBrightness = clamp01(prefs.getFloat("gb", state.globalBrightness));
        state.fanTempThreshold = prefs.getFloat("fan_thr", state.fanTempThreshold);
        state.emergencyTempThreshold = prefs.getFloat("emg_thr", state.emergencyTempThreshold);
        state.energyDailyWh = prefs.getFloat("e_daily", state.energyDailyWh);
        state.energyTotalWh = prefs.getFloat("e_total", state.energyTotalWh);
        state.idlePowerW = prefs.getFloat("idle_w", state.idlePowerW);

        char key[16];
        for (int i = 0; i < CHANNEL_COUNT; i++)
        {
            snprintf(key, sizeof(key), "ch%d_b", i);
            state.channels[i].brightness = clamp01(prefs.getFloat(key, state.channels[i].brightness));
            snprintf(key, sizeof(key), "ch%d_on", i);
            state.channels[i].autoOn = clampInt(prefs.getInt(key, state.channels[i].autoOn), 0, MINUTES_PER_DAY - 1);
            snprintf(key, sizeof(key), "ch%d_off", i);
            state.channels[i].autoOff = clampInt(prefs.getInt(key, state.channels[i].autoOff), 0, MINUTES_PER_DAY - 1);
            snprintf(key, sizeof(key), "ch%d_tr", i);
            state.channels[i].transitionMin = clampInt(prefs.getInt(key, state.channels[i].transitionMin), 0, 180);
            snprintf(key, sizeof(key), "ch%d_p10", i);
            state.p10[i] = prefs.getFloat(key, state.p10[i]);
            snprintf(key, sizeof(key), "ch%d_p50", i);
            state.p50[i] = prefs.getFloat(key, state.p50[i]);
            snprintf(key, sizeof(key), "ch%d_p100", i);
            state.p100[i] = prefs.getFloat(key, state.p100[i]);
        }

        for (int i = 0; i < GROUP_COUNT; i++)
        {
            snprintf(key, sizeof(key), "gr%d_nm", i);
            state.groups[i].name = prefs.getString(key, state.groups[i].name);
            snprintf(key, sizeof(key), "gr%d_mask", i);
            state.groups[i].mask = prefs.getInt(key, state.groups[i].mask);
            snprintf(key, sizeof(key), "gr%d_br", i);
            state.groups[i].brightness = prefs.getInt(key, state.groups[i].brightness);
            snprintf(key, sizeof(key), "gr%d_on", i);
            state.groups[i].onMin = prefs.getInt(key, state.groups[i].onMin);
            snprintf(key, sizeof(key), "gr%d_off", i);
            state.groups[i].offMin = prefs.getInt(key, state.groups[i].offMin);
            snprintf(key, sizeof(key), "gr%d_tr", i);
            state.groups[i].transitionMin = prefs.getInt(key, state.groups[i].transitionMin);
        }

        state.moon.enabled = prefs.getInt("mn_en", state.moon.enabled);
        state.moon.intensity = prefs.getInt("mn_int", state.moon.intensity);
        state.moon.mask = prefs.getInt("mn_mask", state.moon.mask);
        state.moon.nightStart = prefs.getInt("mn_ns", state.moon.nightStart);
        state.moon.nightEnd = prefs.getInt("mn_ne", state.moon.nightEnd);
        state.moon.transitionSec = prefs.getInt("mn_tr", state.moon.transitionSec);
        state.moon.phase = prefs.getFloat("mn_ph", state.moon.phase);
        state.moon.lastSyncYm = prefs.getInt("mn_sync", state.moon.lastSyncYm);
        state.moon.riseMin = prefs.getInt("mn_rise", state.moon.riseMin);
        state.moon.setMin = prefs.getInt("mn_set", state.moon.setMin);

        state.storm.enabled = prefs.getInt("st_en", state.storm.enabled);
        state.storm.intensity = prefs.getInt("st_int", state.storm.intensity);
        state.storm.days = prefs.getInt("st_days", state.storm.days);
        state.storm.durationMin = prefs.getInt("st_dur", state.storm.durationMin);
        state.storm.randomMode = prefs.getInt("st_rnd", state.storm.randomMode);
        state.storm.mask = prefs.getInt("st_mask", state.storm.mask);
        state.storm.transitionSec = prefs.getInt("st_tr", state.storm.transitionSec);

        state.clouds.enabled = prefs.getInt("cl_en", state.clouds.enabled);
        state.clouds.intensity = prefs.getInt("cl_int", state.clouds.intensity);
        state.clouds.days = prefs.getInt("cl_days", state.clouds.days);
        state.clouds.durationMin = prefs.getInt("cl_dur", state.clouds.durationMin);
        state.clouds.randomMode = prefs.getInt("cl_rnd", state.clouds.randomMode);
        state.clouds.mask = prefs.getInt("cl_mask", state.clouds.mask);
        state.clouds.transitionSec = prefs.getInt("cl_tr", state.clouds.transitionSec);

        state.coverFanLevel = clamp01(prefs.getFloat("cf_lvl", state.coverFanLevel));
        state.coverFanCycleEnabled = prefs.getInt("cf_cyc", state.coverFanCycleEnabled);
        state.coverFanOnMin = clampInt(prefs.getInt("cf_on", state.coverFanOnMin), 1, 60);
        state.coverFanOffMin = clampInt(prefs.getInt("cf_off", state.coverFanOffMin), 1, 60);

        wifi.configured = prefs.getBool("w_cfg", wifi.configured);
        wifi.ssid = prefs.getString("w_ssid", wifi.ssid);
        wifi.password = prefs.getString("w_pass", wifi.password);
        wifi.dhcp = prefs.getBool("w_dhcp", wifi.dhcp);
        wifi.staticIp = prefs.getString("w_ip", wifi.staticIp);
        wifi.gateway = prefs.getString("w_gw", wifi.gateway);
        wifi.subnet = prefs.getString("w_sn", wifi.subnet);

        mqtt.enabled = prefs.getBool("m_en", mqtt.enabled);
        mqtt.host = prefs.getString("m_host", mqtt.host);
        mqtt.port = prefs.getInt("m_port", mqtt.port);
        mqtt.user = prefs.getString("m_user", mqtt.user);
        mqtt.password = prefs.getString("m_pass", mqtt.password);
        mqtt.topic = prefs.getString("m_topic", mqtt.topic);

        prefs.end();
        return true;
    }

    bool save()
    {
        const DeviceState &state = g_state;
        const WiFiConfig &wifi = g_wifi;
        const MqttConfig &mqtt = g_mqtt;

        prefs.begin(kNvsNamespace, false);

        prefs.putFloat("gb", state.globalBrightness);
        prefs.putFloat("fan_thr", state.fanTempThreshold);
        prefs.putFloat("emg_thr", state.emergencyTempThreshold);
        prefs.putFloat("e_daily", state.energyDailyWh);
        prefs.putFloat("e_total", state.energyTotalWh);
        prefs.putFloat("idle_w", state.idlePowerW);

        char key[16];
        for (int i = 0; i < CHANNEL_COUNT; i++)
        {
            snprintf(key, sizeof(key), "ch%d_b", i);
            prefs.putFloat(key, state.channels[i].brightness);
            snprintf(key, sizeof(key), "ch%d_on", i);
            prefs.putInt(key, state.channels[i].autoOn);
            snprintf(key, sizeof(key), "ch%d_off", i);
            prefs.putInt(key, state.channels[i].autoOff);
            snprintf(key, sizeof(key), "ch%d_tr", i);
            prefs.putInt(key, state.channels[i].transitionMin);
            snprintf(key, sizeof(key), "ch%d_p10", i);
            prefs.putFloat(key, state.p10[i]);
            snprintf(key, sizeof(key), "ch%d_p50", i);
            prefs.putFloat(key, state.p50[i]);
            snprintf(key, sizeof(key), "ch%d_p100", i);
            prefs.putFloat(key, state.p100[i]);
        }

        for (int i = 0; i < GROUP_COUNT; i++)
        {
            snprintf(key, sizeof(key), "gr%d_nm", i);
            prefs.putString(key, state.groups[i].name);
            snprintf(key, sizeof(key), "gr%d_mask", i);
            prefs.putInt(key, state.groups[i].mask);
            snprintf(key, sizeof(key), "gr%d_br", i);
            prefs.putInt(key, state.groups[i].brightness);
            snprintf(key, sizeof(key), "gr%d_on", i);
            prefs.putInt(key, state.groups[i].onMin);
            snprintf(key, sizeof(key), "gr%d_off", i);
            prefs.putInt(key, state.groups[i].offMin);
            snprintf(key, sizeof(key), "gr%d_tr", i);
            prefs.putInt(key, state.groups[i].transitionMin);
        }

        prefs.putInt("mn_en", state.moon.enabled);
        prefs.putInt("mn_int", state.moon.intensity);
        prefs.putInt("mn_mask", state.moon.mask);
        prefs.putInt("mn_ns", state.moon.nightStart);
        prefs.putInt("mn_ne", state.moon.nightEnd);
        prefs.putInt("mn_tr", state.moon.transitionSec);
        prefs.putFloat("mn_ph", state.moon.phase);
        prefs.putInt("mn_sync", state.moon.lastSyncYm);
        prefs.putInt("mn_rise", state.moon.riseMin);
        prefs.putInt("mn_set", state.moon.setMin);

        prefs.putInt("st_en", state.storm.enabled);
        prefs.putInt("st_int", state.storm.intensity);
        prefs.putInt("st_days", state.storm.days);
        prefs.putInt("st_dur", state.storm.durationMin);
        prefs.putInt("st_rnd", state.storm.randomMode);
        prefs.putInt("st_mask", state.storm.mask);
        prefs.putInt("st_tr", state.storm.transitionSec);

        prefs.putInt("cl_en", state.clouds.enabled);
        prefs.putInt("cl_int", state.clouds.intensity);
        prefs.putInt("cl_days", state.clouds.days);
        prefs.putInt("cl_dur", state.clouds.durationMin);
        prefs.putInt("cl_rnd", state.clouds.randomMode);
        prefs.putInt("cl_mask", state.clouds.mask);
        prefs.putInt("cl_tr", state.clouds.transitionSec);

        prefs.putFloat("cf_lvl", state.coverFanLevel);
        prefs.putInt("cf_cyc", state.coverFanCycleEnabled);
        prefs.putInt("cf_on", state.coverFanOnMin);
        prefs.putInt("cf_off", state.coverFanOffMin);

        prefs.putBool("w_cfg", wifi.configured);
        prefs.putString("w_ssid", wifi.ssid);
        prefs.putString("w_pass", wifi.password);
        prefs.putBool("w_dhcp", wifi.dhcp);
        prefs.putString("w_ip", wifi.staticIp);
        prefs.putString("w_gw", wifi.gateway);
        prefs.putString("w_sn", wifi.subnet);

        prefs.putBool("m_en", mqtt.enabled);
        prefs.putString("m_host", mqtt.host);
        prefs.putInt("m_port", mqtt.port);
        prefs.putString("m_user", mqtt.user);
        prefs.putString("m_pass", mqtt.password);
        prefs.putString("m_topic", mqtt.topic);

        prefs.end();
        return true;
    }

    void saveNetworkConfig()
    {
        save();
    }

    void setWifiConfig(const WiFiConfig &cfg)
    {
        g_wifi = cfg;
        saveNetworkConfig();
    }

    WiFiConfig get_wifi_config()
    {
        return g_wifi;
    }

    bool factory_reset()
    {
        prefs.begin(kNvsNamespace, false);
        prefs.clear();
        prefs.end();
        return true;
    }

} // namespace ConfigManager
