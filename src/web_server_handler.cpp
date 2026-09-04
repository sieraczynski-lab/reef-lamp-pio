#include "web_server_handler.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>
#include <Update.h>
#include <WiFi.h>

#include "app_context.h"
#include "config_manager.h"
#include "mqtt_handler.h"

namespace
{

    AsyncWebServer server(80);
    String httpLog[64];
    uint32_t httpLogCount = 0;
    bool otaInProgress = false;
    bool otaLastOk = false;
    size_t otaWrittenBytes = 0;
    String otaLastFile;
    String otaLastError;
    int otaLastCommand = U_FLASH;

    bool isFilesystemOtaType(const String &type)
    {
        return type.equalsIgnoreCase("fs") || type.equalsIgnoreCase("filesystem") ||
               type.equalsIgnoreCase("littlefs") || type.equalsIgnoreCase("spiffs");
    }

    String getParam(AsyncWebServerRequest *request, const char *name, const String &fallback = "")
    {
        if (!request->hasParam(name))
            return fallback;
        return request->getParam(name)->value();
    }

    int getParamInt(AsyncWebServerRequest *request, const char *name, int fallback)
    {
        if (!request->hasParam(name))
            return fallback;
        return request->getParam(name)->value().toInt();
    }

    float getParamFloat(AsyncWebServerRequest *request, const char *name, float fallback)
    {
        if (!request->hasParam(name))
            return fallback;
        return request->getParam(name)->value().toFloat();
    }

    void sendJson(AsyncWebServerRequest *request, const JsonDocument &doc, int code = 200)
    {
        String out;
        serializeJson(doc, out);
        request->send(code, "application/json", out);
    }

    void pushHttpEvent(const String &evt)
    {
        httpLog[httpLogCount % 64] = evt;
        httpLogCount++;
    }

    String wifiModeToString()
    {
        if (g_apMode)
            return "ap";
        if (g_wifiConnected)
            return "sta";
        return "offline";
    }

    void registerStateEndpoints()
    {
        server.on("/api/states", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/states");
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (int i = 0; i < CHANNEL_COUNT; i++) {
      JsonObject o = arr.add<JsonObject>();
      o["id"] = String("channel_") + String(i + 1);
      o["state"] = g_state.channels[i].brightness > 0.0001f ? "ON" : "OFF";
      o["brightness"] = g_state.channels[i].brightness;
    }
    sendJson(request, doc); });

        server.on("/api/schedule", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/schedule");
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (int i = 0; i < CHANNEL_COUNT; i++) {
      JsonObject o = arr.add<JsonObject>();
      o["channel"] = i + 1;
      o["brightness"] = g_state.channels[i].brightness;
      o["timeOn"] = minToHHMM(g_state.channels[i].autoOn);
      o["timeOff"] = minToHHMM(g_state.channels[i].autoOff);
      o["transition"] = g_state.channels[i].transitionMin;
    }
    sendJson(request, doc); });

        server.on("/api/global_brightness", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/global_brightness");
    if (request->hasParam("f")) {
      g_state.globalBrightness = clamp01(getParamFloat(request, "f", g_state.globalBrightness));
    } else if (request->hasParam("p")) {
      float p = getParamFloat(request, "p", g_state.globalBrightness * 100.0f);
      g_state.globalBrightness = clamp01(p / 100.0f);
    }
    saveConfigNow();
    requestManualApply(true);

    JsonDocument doc;
    doc["ok"] = true;
    doc["factor"] = g_state.globalBrightness;
    doc["percent"] = (int)roundf(g_state.globalBrightness * 100.0f);
    sendJson(request, doc); });

        server.on("/api/global_brightness_status", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/global_brightness_status");
    JsonDocument doc;
    doc["factor"] = g_state.globalBrightness;
    doc["percent"] = (int)roundf(g_state.globalBrightness * 100.0f);
    doc["manual_pending"] = g_state.lastManualEvent.lastMs > 0;
    JsonObject evt = doc["last_event"].to<JsonObject>();
    evt["counter"] = g_state.lastManualEvent.counter;
    evt["timestamp_ms"] = g_state.lastManualEvent.lastMs;
    evt["source"] = g_state.lastManualEvent.source;
    sendJson(request, doc); });

        server.on("/api/energy_status", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/energy_status");
    JsonDocument doc;
    float p = estimatePowerW();
    doc["power_w"] = p;
    doc["energy_wh_daily"] = g_state.energyDailyWh;
    doc["energy_wh_total"] = g_state.energyTotalWh;
    doc["energy_kwh_total"] = g_state.energyTotalWh / 1000.0f;
    sendJson(request, doc); });
    }

    void registerChannelEndpoints()
    {
        server.on("/api/set_channel", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/set_channel");
    int ch = getParamInt(request, "ch", 0) - 1;
    if (ch < 0 || ch >= CHANNEL_COUNT) {
      request->send(400, "application/json", "{\"ok\":false,\"error\":\"invalid channel\"}");
      return;
    }

    float b = clamp01(getParamFloat(request, "b", g_state.channels[ch].brightness));
    float t = max(0.0f, getParamFloat(request, "t", 0.0f));

    g_state.channels[ch].brightness = b;
    g_state.channels[ch].manualOverrideMs = millis();
    g_state.lastManualEvent.counter++;
    g_state.lastManualEvent.lastMs = millis();
    g_state.lastManualEvent.channel = ch + 1;
    g_state.lastManualEvent.level = b;
    g_state.lastManualEvent.transitionS = t;
    g_state.lastManualEvent.source = "api:set_channel";

    saveConfigNow();
    requestManualApply(true);

    JsonDocument doc;
    doc["ok"] = true;
    doc["channel"] = ch + 1;
    doc["brightness"] = b;
    sendJson(request, doc); });

        server.on("/api/set_channel_times", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/set_channel_times");
    int ch = getParamInt(request, "ch", 0) - 1;
    if (ch < 0 || ch >= CHANNEL_COUNT) {
      request->send(400, "application/json", "{\"ok\":false,\"error\":\"invalid channel\"}");
      return;
    }

    int on_h = clampInt(getParamInt(request, "on_h", 6), 0, 23);
    int on_m = clampInt(getParamInt(request, "on_m", 0), 0, 59);
    int off_h = clampInt(getParamInt(request, "off_h", 18), 0, 23);
    int off_m = clampInt(getParamInt(request, "off_m", 0), 0, 59);
    int tr = clampInt(getParamInt(request, "tr", 30), 0, 180);

    g_state.channels[ch].autoOn = on_h * 60 + on_m;
    g_state.channels[ch].autoOff = off_h * 60 + off_m;
    g_state.channels[ch].transitionMin = tr;

    saveConfigNow();
    applyScheduleNow();

    request->send(200, "application/json", "{\"ok\":true}"); });

        server.on("/api/all_off", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/all_off");
    setAllOffNow();
    saveConfigNow();
    request->send(200, "application/json", "{\"ok\":true}"); });

        server.on("/api/all_on", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/all_on");
    setAllOnNow();
    saveConfigNow();
    request->send(200, "application/json", "{\"ok\":true}"); });

        server.on("/api/schedule_apply", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/schedule_apply");
    // Harmonogram ma przejac sterowanie natychmiast: wyzeruj reczny override
    // kazdego kanalu (inaczej trzeba by czekac do 10 minut) i odmutuj global brightness.
    for (int i = 0; i < CHANNEL_COUNT; i++) {
      g_state.channels[i].manualOverrideMs = 0;
    }
    g_state.globalBrightness = 1.0f;
    applyScheduleNow();
    request->send(200, "application/json", "{\"ok\":true}"); });
    }

    void registerGroupEndpoints()
    {
        server.on("/api/groups", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/groups");
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (int i = 0; i < GROUP_COUNT; i++) {
      JsonObject g = arr.add<JsonObject>();
      g["id"] = i + 1;
      g["name"] = g_state.groups[i].name;
      g["mask"] = g_state.groups[i].mask;
      g["brightness"] = g_state.groups[i].brightness;
      g["timeOn"] = minToHHMM(g_state.groups[i].onMin);
      g["timeOff"] = minToHHMM(g_state.groups[i].offMin);
      g["transition"] = g_state.groups[i].transitionMin;
    }
    sendJson(request, doc); });

        server.on(
            "/api/set_groups", HTTP_POST,
            [](AsyncWebServerRequest *request)
            {
                pushHttpEvent("POST /api/set_groups");
                request->send(200, "application/json", "{\"ok\":true}");
            },
            nullptr,
            [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total)
            {
                static String body;
                if (index == 0)
                    body = "";
                body += String((const char *)data).substring(0, len);
                if (index + len != total)
                    return;

                JsonDocument doc;
                if (deserializeJson(doc, body) != DeserializationError::Ok || !doc.is<JsonArray>())
                {
                    request->send(400, "application/json", "{\"ok\":false,\"error\":\"invalid json\"}");
                    return;
                }

                JsonArray arr = doc.as<JsonArray>();
                for (int i = 0; i < GROUP_COUNT && i < (int)arr.size(); i++)
                {
                    JsonObject g = arr[i];
                    g_state.groups[i].name = (const char *)(g["name"] | g_state.groups[i].name.c_str());
                    g_state.groups[i].mask = g["mask"] | g_state.groups[i].mask;
                    g_state.groups[i].brightness = clampInt((int)(g["brightness"] | g_state.groups[i].brightness), 0, 100);
                    g_state.groups[i].onMin = hhmmToMin((const char *)(g["timeOn"] | minToHHMM(g_state.groups[i].onMin).c_str()));
                    g_state.groups[i].offMin = hhmmToMin((const char *)(g["timeOff"] | minToHHMM(g_state.groups[i].offMin).c_str()));
                    g_state.groups[i].transitionMin = clampInt((int)(g["transition"] | g_state.groups[i].transitionMin), 0, 180);
                }

                saveConfigNow();
                applyScheduleNow();
            });

        server.on("/api/get_group", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/get_group");
    int id = getParamInt(request, "id", 1);
    int idx = id - 1;
    if (idx < 0 || idx >= GROUP_COUNT) {
      request->send(400, "application/json", "{\"ok\":false,\"error\":\"invalid group\"}");
      return;
    }

    JsonDocument doc;
    doc["id"] = id;
    doc["name"] = g_state.groups[idx].name;
    doc["mask"] = g_state.groups[idx].mask;
    doc["brightness"] = g_state.groups[idx].brightness;
    doc["on_h"] = g_state.groups[idx].onMin / 60;
    doc["on_m"] = g_state.groups[idx].onMin % 60;
    doc["off_h"] = g_state.groups[idx].offMin / 60;
    doc["off_m"] = g_state.groups[idx].offMin % 60;
    doc["tr"] = g_state.groups[idx].transitionMin;
    sendJson(request, doc); });

        server.on("/api/update_group", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/update_group");
    int id = getParamInt(request, "id", 1);
    int idx = id - 1;
    if (idx < 0 || idx >= GROUP_COUNT) {
      request->send(400, "application/json", "{\"ok\":false,\"error\":\"invalid group\"}");
      return;
    }

    if (request->hasParam("name")) g_state.groups[idx].name = getParam(request, "name");
    if (request->hasParam("mask")) g_state.groups[idx].mask = getParamInt(request, "mask", g_state.groups[idx].mask);
    if (request->hasParam("brightness")) {
      g_state.groups[idx].brightness = clampInt(getParamInt(request, "brightness", g_state.groups[idx].brightness), 0, 100);
    }
    if (request->hasParam("on_h") || request->hasParam("on_m")) {
      int h = clampInt(getParamInt(request, "on_h", g_state.groups[idx].onMin / 60), 0, 23);
      int m = clampInt(getParamInt(request, "on_m", g_state.groups[idx].onMin % 60), 0, 59);
      g_state.groups[idx].onMin = h * 60 + m;
    }
    if (request->hasParam("off_h") || request->hasParam("off_m")) {
      int h = clampInt(getParamInt(request, "off_h", g_state.groups[idx].offMin / 60), 0, 23);
      int m = clampInt(getParamInt(request, "off_m", g_state.groups[idx].offMin % 60), 0, 59);
      g_state.groups[idx].offMin = h * 60 + m;
    }
    if (request->hasParam("tr")) {
      g_state.groups[idx].transitionMin = clampInt(getParamInt(request, "tr", g_state.groups[idx].transitionMin), 0, 180);
    }

    saveConfigNow();
    applyScheduleNow();
    request->send(200, "application/json", "{\"ok\":true}"); });
    }

    void registerFanEndpoints()
    {
        server.on("/api/fan_config", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/fan_config");
    JsonDocument doc;
    doc["temp_threshold"] = g_state.fanTempThreshold;
    doc["current_state"] = g_state.fanCurrentLevel > 0 ? 1 : 0;
    doc["mode"] = "on_off";
    sendJson(request, doc); });

        server.on("/api/set_fan_temp_threshold", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/set_fan_temp_threshold");
    g_state.fanTempThreshold = getParamFloat(request, "temp", g_state.fanTempThreshold);
    saveConfigNow();
    request->send(200, "application/json", "{\"ok\":true}"); });

        server.on("/api/set_fan_state", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/set_fan_state");
    String st = getParam(request, "state", "off");
    bool on = st.equalsIgnoreCase("on");
    g_state.fanCurrentLevel = on ? 100 : 0;
    setTempFanOutput(on);
    JsonDocument doc;
    doc["temperature"] = g_state.temperatureC;
    doc["is_on"] = g_state.fanCurrentLevel > 0;
    doc["state"] = g_state.fanCurrentLevel > 0 ? 1 : 0;
    sendJson(request, doc); });

        // Odczyt stanu wentylatora bez efektow ubocznych (frontend woła to przy kazdym odswiezeniu UI).
        server.on("/api/fan_state", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/fan_state");
    JsonDocument doc;
    doc["temperature"] = g_state.temperatureC;
    doc["is_on"] = g_state.fanCurrentLevel > 0;
    doc["state"] = g_state.fanCurrentLevel > 0 ? 1 : 0;
    sendJson(request, doc); });

        server.on("/api/temperature", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/temperature");
    JsonDocument doc;
    doc["temperature"] = g_state.temperatureC;
    sendJson(request, doc); });

        server.on("/api/cover_fan_config", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/cover_fan_config");
    JsonDocument doc;
    doc["speed"] = (int)roundf(g_state.coverFanLevel * 100.0f);
    doc["cycle_enabled"] = g_state.coverFanCycleEnabled;
    doc["on_minutes"] = g_state.coverFanOnMin;
    doc["off_minutes"] = g_state.coverFanOffMin;
    doc["cycle_phase"] = g_state.coverFanCyclePhase;
    doc["cycle_remaining"] = g_state.coverFanCycleRemaining;
    sendJson(request, doc); });

        server.on("/api/cover_fan_state", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/cover_fan_state");
    JsonDocument doc;
    doc["speed"] = (int)roundf(g_state.coverFanLevel * 100.0f);
    doc["active"] = g_state.coverFanLevel > 0.01f;
    doc["cycle_enabled"] = g_state.coverFanCycleEnabled;
    sendJson(request, doc); });

        server.on("/api/set_cover_fan_speed", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/set_cover_fan_speed");
    int speed = clampInt(getParamInt(request, "speed", 50), 0, 100);
    g_state.coverFanLevel = speed / 100.0f;
    setCoverFanOutput(g_state.coverFanLevel);
    saveConfigNow();
    request->send(200, "application/json", "{\"ok\":true}"); });

        server.on("/api/set_cover_fan_cycle", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/set_cover_fan_cycle");
    g_state.coverFanCycleEnabled = getParamInt(request, "enabled", 0) != 0;
    g_state.coverFanOnMin = clampInt(getParamInt(request, "on_min", g_state.coverFanOnMin), 1, 60);
    g_state.coverFanOffMin = clampInt(getParamInt(request, "off_min", g_state.coverFanOffMin), 1, 60);
    g_state.coverFanCyclePhase = 1;
    g_state.coverFanCycleRemaining = g_state.coverFanOnMin;
    saveConfigNow();
    request->send(200, "application/json", "{\"ok\":true}"); });
    }

    void fillEffectStatus(JsonObject obj, const EffectRandom &e)
    {
        obj["enabled"] = e.enabled;
        obj["active"] = e.active;
        obj["intensity"] = e.intensity;
        obj["mask"] = e.mask;
        obj["days"] = e.days;
        obj["duration_min"] = e.durationMin;
        obj["random"] = e.randomMode;
        obj["transition_sec"] = e.transitionSec;
        obj["next_start_min"] = e.nextStartMin;
        obj["end_min"] = e.endMin;
        obj["next_start"] = e.nextStartMin >= 0 ? minToHHMM(e.nextStartMin) : "--:--";
        obj["end"] = e.endMin >= 0 ? minToHHMM(e.endMin) : "--:--";
        obj["remaining_min"] = e.endMin >= 0 ? max(0, e.endMin - currentMinuteOfDay()) : -1;
    }

    void registerEffectEndpoints()
    {
        server.on("/api/effects/moon/status", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/effects/moon/status");
    JsonDocument doc;
    doc["enabled"] = g_state.moon.enabled;
    doc["active"] = g_state.moon.active;
    doc["intensity"] = g_state.moon.intensity;
    doc["channels_mask"] = g_state.moon.mask;
    doc["night_start_min"] = g_state.moon.nightStart;
    doc["night_end_min"] = g_state.moon.nightEnd;
    doc["transition_sec"] = g_state.moon.transitionSec;
    doc["phase"] = g_state.moon.phase;
    doc["rise"] = g_state.moon.riseMin >= 0 ? minToHHMM(g_state.moon.riseMin) : "--:--";
    doc["set"] = g_state.moon.setMin >= 0 ? minToHHMM(g_state.moon.setMin) : "--:--";
    doc["last_sync"] = g_state.moon.lastSyncYm;
    sendJson(request, doc); });

        server.on("/api/effects/moon/config", HTTP_POST, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("POST /api/effects/moon/config");
    if (request->hasParam("enabled", true)) g_state.moon.enabled = request->getParam("enabled", true)->value().toInt() != 0;
    if (request->hasParam("intensity", true)) g_state.moon.intensity = clampInt(request->getParam("intensity", true)->value().toInt(), 0, 100);
    if (request->hasParam("mask", true)) g_state.moon.mask = request->getParam("mask", true)->value().toInt();
    if (request->hasParam("night_start", true)) g_state.moon.nightStart = clampInt(request->getParam("night_start", true)->value().toInt(), 0, MINUTES_PER_DAY - 1);
    if (request->hasParam("night_end", true)) g_state.moon.nightEnd = clampInt(request->getParam("night_end", true)->value().toInt(), 0, MINUTES_PER_DAY - 1);
    if (request->hasParam("transition", true)) g_state.moon.transitionSec = clampInt(request->getParam("transition", true)->value().toInt(), 0, 120);
    saveConfigNow();
    applyScheduleNow();
    request->send(200, "application/json", "{\"ok\":true}"); });

        server.on("/api/effects/moon/sync", HTTP_POST, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("POST /api/effects/moon/sync");
    updateMoonPhase();
    saveConfigNow();
    request->send(200, "application/json", "{\"ok\":true}"); });

        server.on("/api/effects/moon/apply", HTTP_POST, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("POST /api/effects/moon/apply");
    applyScheduleNow();
    request->send(200, "application/json", "{\"ok\":true}"); });

        auto setEffectCfg = [](EffectRandom &e, AsyncWebServerRequest *request)
        {
            if (request->hasParam("enabled", true))
                e.enabled = request->getParam("enabled", true)->value().toInt() != 0;
            if (request->hasParam("intensity", true))
                e.intensity = clampInt(request->getParam("intensity", true)->value().toInt(), 0, 100);
            if (request->hasParam("days", true))
                e.days = clampInt(request->getParam("days", true)->value().toInt(), 1, 31);
            if (request->hasParam("duration", true))
                e.durationMin = clampInt(request->getParam("duration", true)->value().toInt(), 1, 120);
            if (request->hasParam("random", true))
                e.randomMode = request->getParam("random", true)->value().toInt() != 0;
            if (request->hasParam("mask", true))
                e.mask = request->getParam("mask", true)->value().toInt();
            if (request->hasParam("transition", true))
                e.transitionSec = clampInt(request->getParam("transition", true)->value().toInt(), 0, 120);
        };

        server.on("/api/effects/storm/status", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/effects/storm/status");
    JsonDocument doc;
    fillEffectStatus(doc.to<JsonObject>(), g_state.storm);
    sendJson(request, doc); });

        server.on("/api/effects/clouds/status", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/effects/clouds/status");
    JsonDocument doc;
    fillEffectStatus(doc.to<JsonObject>(), g_state.clouds);
    sendJson(request, doc); });

        server.on("/api/effects/storm/config", HTTP_POST, [setEffectCfg](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("POST /api/effects/storm/config");
    setEffectCfg(g_state.storm, request);
    saveConfigNow();
    request->send(200, "application/json", "{\"ok\":true}"); });

        server.on("/api/effects/clouds/config", HTTP_POST, [setEffectCfg](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("POST /api/effects/clouds/config");
    setEffectCfg(g_state.clouds, request);
    saveConfigNow();
    request->send(200, "application/json", "{\"ok\":true}"); });

        server.on("/api/effects/storm/trigger", HTTP_POST, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("POST /api/effects/storm/trigger");
    g_state.storm.active = 1;
    g_state.storm.currentStartMin = currentMinuteOfDay();
    g_state.storm.endMin = (g_state.storm.currentStartMin + g_state.storm.durationMin) % MINUTES_PER_DAY;
    request->send(200, "application/json", "{\"ok\":true}"); });

        server.on("/api/effects/clouds/trigger", HTTP_POST, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("POST /api/effects/clouds/trigger");
    g_state.clouds.active = 1;
    g_state.clouds.currentStartMin = currentMinuteOfDay();
    g_state.clouds.endMin = (g_state.clouds.currentStartMin + g_state.clouds.durationMin) % MINUTES_PER_DAY;
    request->send(200, "application/json", "{\"ok\":true}"); });
    }

    void registerWifiEndpoints()
    {
        server.on("/api/wifi_status", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/wifi_status");
    JsonDocument doc;
    doc["mode"] = wifiModeToString();
    doc["connected"] = g_wifiConnected;
    doc["ap_mode"] = g_apMode;
    doc["ssid"] = g_wifiConnected ? WiFi.SSID() : (g_apMode ? WiFi.softAPSSID() : "");
    doc["ip"] = g_apMode ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
    doc["rssi"] = g_wifiConnected ? WiFi.RSSI() : 0;
    sendJson(request, doc); });

        server.on("/api/wifi_config", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("GET /api/wifi_config");
    JsonDocument doc;
    doc["configured"] = g_wifi.configured;
    doc["ssid"] = g_wifi.ssid;
    doc["password"] = g_wifi.password.length() ? "********" : "";
    doc["dhcp"] = g_wifi.dhcp;
    doc["static_ip"] = g_wifi.staticIp;
    doc["gateway"] = g_wifi.gateway;
    doc["subnet"] = g_wifi.subnet;
    doc["mqtt_enabled"] = g_mqtt.enabled;
    doc["mqtt_host"] = g_mqtt.host;
    doc["mqtt_port"] = g_mqtt.port;
    doc["mqtt_user"] = g_mqtt.user;
    doc["mqtt_password"] = g_mqtt.password.length() ? "********" : "";
    doc["mqtt_topic"] = g_mqtt.topic;
    doc["mqtt_connected"] = MqttHandler::isConnected();
    doc["ap_mode"] = g_apMode;
    doc["connected"] = g_wifiConnected;
    sendJson(request, doc); });

        server.on(
            "/api/wifi_config", HTTP_POST,
            [](AsyncWebServerRequest *request)
            {
                pushHttpEvent("POST /api/wifi_config");
                g_wifi.configured = g_wifi.ssid.length() > 0;
                ConfigManager::setWifiConfig(g_wifi);
                ConfigManager::saveNetworkConfig();
                request->send(200, "application/json", "{\"ok\":true}");
            },
            nullptr,
            [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total)
            {
                static String body;
                if (index == 0)
                    body = "";
                body += String((const char *)data).substring(0, len);
                if (index + len != total)
                    return;

                JsonDocument doc;
                if (deserializeJson(doc, body) != DeserializationError::Ok)
                {
                    request->send(400, "application/json", "{\"ok\":false,\"error\":\"invalid json\"}");
                    return;
                }

                if (!doc["ssid"].isNull())
                    g_wifi.ssid = (const char *)doc["ssid"];
                if (!doc["password"].isNull())
                {
                    String p = (const char *)doc["password"];
                    if (p != "********")
                        g_wifi.password = p;
                }
                if (!doc["dhcp"].isNull())
                    g_wifi.dhcp = doc["dhcp"].as<bool>();
                if (!doc["static_ip"].isNull())
                    g_wifi.staticIp = (const char *)doc["static_ip"];
                if (!doc["gateway"].isNull())
                    g_wifi.gateway = (const char *)doc["gateway"];
                if (!doc["subnet"].isNull())
                    g_wifi.subnet = (const char *)doc["subnet"];

                if (!doc["mqtt_enabled"].isNull())
                    g_mqtt.enabled = doc["mqtt_enabled"].as<bool>();
                if (!doc["mqtt_host"].isNull())
                    g_mqtt.host = (const char *)doc["mqtt_host"];
                if (!doc["mqtt_port"].isNull())
                    g_mqtt.port = clampInt((int)doc["mqtt_port"], 1, 65535);
                if (!doc["mqtt_user"].isNull())
                    g_mqtt.user = (const char *)doc["mqtt_user"];
                if (!doc["mqtt_password"].isNull())
                {
                    String p = (const char *)doc["mqtt_password"];
                    if (p != "********")
                        g_mqtt.password = p;
                }
                if (!doc["mqtt_topic"].isNull())
                    g_mqtt.topic = (const char *)doc["mqtt_topic"];

                if (g_mqtt.topic.isEmpty())
                    g_mqtt.topic = "reef/lamp";

                bool applyNow = doc["apply_now"] | true;
                if (applyNow)
                    g_wifiReconnectRequested = true;
                g_mqttReconnectRequested = true;
            });

        server.on("/api/wifi_reconnect", HTTP_POST, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("POST /api/wifi_reconnect");
    g_wifiReconnectRequested = true;
    g_mqttReconnectRequested = true;
    request->send(200, "application/json", "{\"ok\":true}"); });

        server.on("/api/mqtt_status", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    JsonDocument doc;
    doc["enabled"] = g_mqtt.enabled;
    doc["host"] = g_mqtt.host;
    doc["port"] = g_mqtt.port;
    doc["topic"] = g_mqtt.topic;
    doc["connected"] = MqttHandler::isConnected();
    sendJson(request, doc); });

        server.on("/api/mqtt_config", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    JsonDocument doc;
    doc["enabled"] = g_mqtt.enabled;
    doc["host"] = g_mqtt.host;
    doc["port"] = g_mqtt.port;
    doc["user"] = g_mqtt.user;
    doc["password"] = g_mqtt.password.length() ? "********" : "";
    doc["topic"] = g_mqtt.topic;
    sendJson(request, doc); });

        server.on(
            "/api/mqtt_config", HTTP_POST,
            [](AsyncWebServerRequest *request)
            {
                ConfigManager::saveNetworkConfig();
                g_mqttReconnectRequested = true;
                request->send(200, "application/json", "{\"ok\":true}");
            },
            nullptr,
            [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total)
            {
                static String body;
                if (index == 0)
                    body = "";
                body += String((const char *)data).substring(0, len);
                if (index + len != total)
                    return;

                JsonDocument doc;
                if (deserializeJson(doc, body) != DeserializationError::Ok)
                {
                    request->send(400, "application/json", "{\"ok\":false,\"error\":\"invalid json\"}");
                    return;
                }

                if (!doc["enabled"].isNull())
                    g_mqtt.enabled = doc["enabled"].as<bool>();
                if (!doc["host"].isNull())
                    g_mqtt.host = (const char *)doc["host"];
                if (!doc["port"].isNull())
                    g_mqtt.port = clampInt((int)doc["port"], 1, 65535);
                if (!doc["user"].isNull())
                    g_mqtt.user = (const char *)doc["user"];
                if (!doc["password"].isNull())
                {
                    String p = (const char *)doc["password"];
                    if (p != "********")
                        g_mqtt.password = p;
                }
                if (!doc["topic"].isNull())
                    g_mqtt.topic = (const char *)doc["topic"];

                if (g_mqtt.topic.isEmpty())
                    g_mqtt.topic = "reef/lamp";
            });
    }

    void registerOtaEndpoints()
    {
        server.on("/api/ota/status", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    JsonDocument doc;
    doc["in_progress"] = otaInProgress;
    doc["last_ok"] = otaLastOk;
    doc["written_bytes"] = (uint32_t)otaWrittenBytes;
    doc["last_file"] = otaLastFile;
    doc["last_error"] = otaLastError;
    doc["last_type"] = (otaLastCommand == U_SPIFFS) ? "filesystem" : "firmware";
    doc["version"] = firmwareVersion();
    doc["build_time"] = firmwareBuildTime();
    sendJson(request, doc); });

        server.on("/api/ota", HTTP_GET, [](AsyncWebServerRequest *request)
                  { request->send(405, "application/json", "{\"ok\":false,\"error\":\"use POST multipart/form-data\"}"); });

        // POST /api/ota?type=firmware|fs - domyslnie firmware (U_FLASH).
        // type=fs|filesystem|littlefs|spiffs -> obraz LittleFS (U_SPIFFS), wymaga odmontowania LittleFS przed zapisem.
        server.on(
            "/api/ota", HTTP_POST,
            [](AsyncWebServerRequest *request)
            {
                otaInProgress = false;

                bool ok = !Update.hasError();
                otaLastOk = ok;
                if (ok)
                {
                    otaLastError = "";
                    request->send(200, "application/json", "{\"ok\":true,\"restarting\":true}");
                    delay(400);
                    ESP.restart();
                    return;
                }

                if (otaLastError.isEmpty())
                {
                    otaLastError = String("Update error #") + String(Update.getError());
                }
                // Jesli aktualizowalismy filesystem i sie nie udalo, odmontowany LittleFS
                // zostalby tak do restartu - zamontuj z powrotem, zeby urzadzenie dzialalo dalej.
                if (otaLastCommand == U_SPIFFS)
                {
                    LittleFS.begin(true);
                }
                request->send(500, "application/json", "{\"ok\":false,\"error\":\"ota failed\"}");
            },
            [](AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final)
            {
                if (index == 0)
                {
                    String type = getParam(request, "type", "firmware");
                    bool isFs = isFilesystemOtaType(type);
                    otaLastCommand = isFs ? U_SPIFFS : U_FLASH;

                    pushHttpEvent(String("POST /api/ota file=") + filename + " type=" + (isFs ? "filesystem" : "firmware"));
                    otaInProgress = true;
                    otaLastOk = false;
                    otaWrittenBytes = 0;
                    otaLastFile = filename;
                    otaLastError = "";

                    if (isFs)
                    {
                        // Musi byc odmontowany zanim zaczniemy nadpisywac ta sama partycje.
                        LittleFS.end();
                    }

                    if (!Update.begin(UPDATE_SIZE_UNKNOWN, otaLastCommand))
                    {
                        otaLastError = String("begin failed #") + String(Update.getError());
                        Update.printError(Serial);
                    }
                }

                if (Update.hasError())
                {
                    return;
                }

                if (len > 0)
                {
                    size_t written = Update.write(data, len);
                    otaWrittenBytes += written;
                    if (written != len)
                    {
                        otaLastError = String("write failed #") + String(Update.getError());
                        Update.printError(Serial);
                        return;
                    }
                }

                if (final)
                {
                    if (!Update.end(true))
                    {
                        otaLastError = String("end failed #") + String(Update.getError());
                        Update.printError(Serial);
                    }
                }
            });
    }

    void registerDebugEndpoints()
    {
        server.on("/api/debug/http_events", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    JsonDocument doc;
    doc["count"] = httpLogCount;
    JsonArray arr = doc["events"].to<JsonArray>();
    uint32_t start = httpLogCount > 64 ? (httpLogCount - 64) : 0;
    for (uint32_t i = start; i < httpLogCount; i++) {
      arr.add(httpLog[i % 64]);
    }
    sendJson(request, doc); });

        server.on("/api/debug/events", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    JsonDocument doc;
    doc["manual_counter"] = g_state.lastManualEvent.counter;
    doc["manual_last_ms"] = g_state.lastManualEvent.lastMs;
    doc["manual_last_channel"] = g_state.lastManualEvent.channel;
    doc["manual_last_level"] = g_state.lastManualEvent.level;
    doc["wifi_reconnect_requested"] = g_wifiReconnectRequested;
    doc["ap_mode"] = g_apMode;
    doc["wifi_connected"] = g_wifiConnected;
    sendJson(request, doc); });

        server.on("/api/debug/manual_status", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    JsonDocument doc;
    JsonArray arr = doc["channels"].to<JsonArray>();
    uint32_t now = millis();
    for (int i = 0; i < CHANNEL_COUNT; i++) {
      JsonObject o = arr.add<JsonObject>();
      o["channel"] = i + 1;
      o["override_age_ms"] = (g_state.channels[i].manualOverrideMs > 0) ? (now - g_state.channels[i].manualOverrideMs) : 0;
      o["brightness"] = g_state.channels[i].brightness;
    }
    doc["global_factor"] = g_state.globalBrightness;
    sendJson(request, doc); });

        server.on("/api/debug/pwm_raw", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    int ch = getParamInt(request, "ch", 1) - 1;
    int level = clampInt(getParamInt(request, "level", -1), -1, 4095);
    if (ch < 0 || ch >= CHANNEL_COUNT) {
      request->send(400, "application/json", "{\"ok\":false,\"error\":\"invalid channel\"}");
      return;
    }
    if (level >= 0) {
      setChannelOutput(ch, level / 4095.0f);
    }

    JsonDocument doc;
    doc["ok"] = true;
    doc["channel"] = ch + 1;
    doc["level"] = (int)roundf(g_state.outputLevels[ch] * 4095.0f);
    sendJson(request, doc); });

        server.on("/api/debug/heap", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    JsonDocument doc;
    doc["free_heap"] = ESP.getFreeHeap();
    doc["min_free_heap"] = ESP.getMinFreeHeap();
    doc["max_alloc_heap"] = ESP.getMaxAllocHeap();
    sendJson(request, doc); });

        server.on("/api/debug/config", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    JsonDocument doc;
    doc["global_brightness"] = g_state.globalBrightness;
    doc["fan_threshold"] = g_state.fanTempThreshold;
    doc["emergency_threshold"] = g_state.emergencyTempThreshold;
    doc["wifi_configured"] = g_wifi.configured;
    doc["wifi_ssid"] = g_wifi.ssid;
    doc["ap_mode"] = g_apMode;
    sendJson(request, doc); });

        server.on("/api/debug/build", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    JsonDocument doc;
    doc["version"] = firmwareVersion();
    doc["build_time"] = firmwareBuildTime();
    doc["board"] = firmwareBoard();
    doc["uptime_ms"] = millis();
    doc["wifi_mode"] = wifiModeToString();
    sendJson(request, doc); });

        server.on("/api/factory_reset", HTTP_GET, [](AsyncWebServerRequest *request)
                  { request->send(405, "application/json", "{\"ok\":false,\"error\":\"use POST\"}"); });

        server.on("/api/factory_reset", HTTP_POST, [](AsyncWebServerRequest *request)
                  {
    pushHttpEvent("POST /api/factory_reset");
    ConfigManager::factory_reset();
    request->send(200, "application/json", "{\"ok\":true,\"restart\":true}");
    delay(250);
    ESP.restart(); });
    }

    // Awaryjna strona konfiguracji WiFi wbudowana w firmware (nie zalezy od LittleFS).
    // Serwowana zawsze, gdy na LittleFS nie ma jeszcze wgranego /index.html (np. swiezy
    // firmware bez uploadfs, urzadzenie w trybie AP) - inaczej pierwsze uruchomienie w
    // trybie AP konczyloby sie 404 bez zadnego sposobu na wpisanie danych WiFi.
    const char *kSetupPageHtml = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ReefLamp - konfiguracja WiFi</title>
<style>
body{font-family:sans-serif;max-width:420px;margin:24px auto;padding:0 16px;background:#111;color:#eee}
input[type=text],input[type=password]{width:100%;padding:8px;margin:6px 0;box-sizing:border-box;font-size:16px}
button{width:100%;padding:10px;margin-top:12px;font-size:16px}
#msg{margin-top:12px;white-space:pre-wrap}
label{font-size:14px;color:#aaa}
.chk{display:flex;align-items:center;gap:8px;margin:10px 0}
.chk input{width:auto;margin:0}
#static-fields{display:none}
</style></head><body>
<h2>ReefLamp - pierwsza konfiguracja WiFi</h2>
<p>Panel SPA nie jest jeszcze wgrany na urzadzenie (brak LittleFS). Wpisz dane sieci domowej,
aby urzadzenie sie z nia polaczylo - pelny panel bedzie dostepny po wgraniu systemu plikow.</p>
<label>SSID</label><input type="text" id="ssid" autocapitalize="off" autocorrect="off">
<label>Haslo</label><input type="password" id="password">
<div class="chk"><input type="checkbox" id="dhcp" checked onchange="toggleStatic()"><label for="dhcp">DHCP (automatyczny adres IP)</label></div>
<div id="static-fields">
<label>Adres IP</label><input type="text" id="static_ip" placeholder="192.168.0.160">
<label>Brama</label><input type="text" id="gateway" placeholder="192.168.0.1">
<label>Maska podsieci</label><input type="text" id="subnet" placeholder="255.255.255.0" value="255.255.255.0">
</div>
<button onclick="save()">Zapisz i polacz</button>
<div id="msg"></div>
<script>
function toggleStatic(){
  document.getElementById('static-fields').style.display = document.getElementById('dhcp').checked ? 'none' : 'block';
}
async function save(){
  const ssid = document.getElementById('ssid').value;
  const password = document.getElementById('password').value;
  const dhcp = document.getElementById('dhcp').checked;
  const msg = document.getElementById('msg');
  msg.textContent = 'Wysylanie...';
  const payload = {ssid, password, dhcp, apply_now:true};
  if (!dhcp) {
    payload.static_ip = document.getElementById('static_ip').value;
    payload.gateway = document.getElementById('gateway').value;
    payload.subnet = document.getElementById('subnet').value;
  }
  try {
    const r = await fetch('/api/wifi_config', {
      method:'POST',
      headers:{'Content-Type':'application/json'},
      body: JSON.stringify(payload)
    });
    const j = await r.json();
    msg.textContent = r.ok ? 'Zapisano. Urzadzenie probuje sie polaczyc z siecia...' : ('Blad: ' + JSON.stringify(j));
  } catch (e) {
    msg.textContent = 'Blad: ' + e.message;
  }
}
</script></body></html>)HTML";

    void registerMiscEndpoints()
    {
        server.on("/health", HTTP_GET, [](AsyncWebServerRequest *request)
                  {
    JsonDocument doc;
    doc["ok"] = true;
    doc["version"] = firmwareVersion();
    doc["build_time"] = firmwareBuildTime();
    doc["board"] = firmwareBoard();
    doc["uptime_ms"] = millis();
    sendJson(request, doc); });

        // no-cache: chroni przed serwowaniem przez przegladarke starych JS/CSS/HTML po aktualizacji.
        server.serveStatic("/", LittleFS, "/").setDefaultFile("index.html").setCacheControl("no-cache");

        server.onNotFound([](AsyncWebServerRequest *request)
                          {
    String url = request->url();
    pushHttpEvent(String("404 ") + url);
    if (url.startsWith("/api/")) {
      request->send(404, "application/json", "{\"ok\":false,\"error\":\"not found\"}");
      return;
    }
    if (LittleFS.exists("/index.html")) {
      request->send(LittleFS, "/index.html", "text/html");
      return;
    }
    request->send(200, "text/html", kSetupPageHtml); });
    }

} // namespace

namespace WebServerHandler
{

    void begin()
    {
        DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");
        DefaultHeaders::Instance().addHeader("Access-Control-Allow-Headers", "Content-Type");
        DefaultHeaders::Instance().addHeader("Access-Control-Allow-Methods", "GET,POST,OPTIONS");

        server.on("/api/", HTTP_OPTIONS, [](AsyncWebServerRequest *request)
                  { request->send(204); });

        registerStateEndpoints();
        registerChannelEndpoints();
        registerGroupEndpoints();
        registerFanEndpoints();
        registerEffectEndpoints();
        registerWifiEndpoints();
        registerOtaEndpoints();
        registerDebugEndpoints();
        registerMiscEndpoints();

        server.begin();
    }

    void loop()
    {
        // AsyncWebServer nie wymaga obsługi w pętli.
    }

} // namespace WebServerHandler
