#include "mqtt_handler.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <PubSubClient.h>
#include <WiFi.h>

#include "app_context.h"

namespace
{

    WiFiClient g_mqttWifiClient;
    PubSubClient g_mqttClient(g_mqttWifiClient);
    bool g_mqttConnected = false;
    uint32_t g_lastMqttAttemptMs = 0;
    uint32_t g_lastPublishMs = 0;

    String baseTopic()
    {
        String t = g_mqtt.topic;
        t.trim();
        if (t.isEmpty())
            t = "reef/lamp";
        return t;
    }

    void publishJson(const String &topic, const JsonDocument &doc, bool retained = false)
    {
        String payload;
        serializeJson(doc, payload);
        g_mqttClient.publish(topic.c_str(), payload.c_str(), retained);
    }

    void publishStatus(const char *status, bool retained = true)
    {
        String topic = baseTopic() + "/status";
        g_mqttClient.publish(topic.c_str(), status, retained);
    }

    void publishTelemetry()
    {
        JsonDocument doc;
        doc["temperature"] = g_state.temperatureC;
        doc["power_w"] = estimatePowerW();
        doc["energy_daily_wh"] = g_state.energyDailyWh;
        doc["energy_total_wh"] = g_state.energyTotalWh;
        doc["global_brightness"] = g_state.globalBrightness;
        doc["wifi_connected"] = g_wifiConnected;
        doc["ap_mode"] = g_apMode;

        String topic = baseTopic() + "/telemetry";
        publishJson(topic, doc, false);
    }

    void mqttCallback(char *, uint8_t *, unsigned int)
    {
        // Reserved for future commands.
    }

    bool canConnect()
    {
        if (!g_mqtt.enabled)
            return false;
        if (g_mqtt.host.isEmpty())
            return false;
        if (!g_wifiConnected)
            return false;
        if (WiFi.status() != WL_CONNECTED)
            return false;
        return true;
    }

    bool connectNow()
    {
        if (!canConnect())
            return false;

        g_mqttClient.setServer(g_mqtt.host.c_str(), (uint16_t)g_mqtt.port);
        g_mqttClient.setCallback(mqttCallback);
        g_mqttClient.setBufferSize(1024);
        g_mqttClient.setKeepAlive(20);

        String clientId = String("reefLamp-") + String((uint32_t)ESP.getEfuseMac(), HEX);
        String willTopic = baseTopic() + "/status";

        bool ok;
        if (!g_mqtt.user.isEmpty())
        {
            ok = g_mqttClient.connect(clientId.c_str(), g_mqtt.user.c_str(), g_mqtt.password.c_str(), willTopic.c_str(), 1, true, "offline");
        }
        else
        {
            ok = g_mqttClient.connect(clientId.c_str(), willTopic.c_str(), 1, true, "offline");
        }

        g_mqttConnected = ok;
        if (ok)
        {
            publishStatus("online", true);
            publishTelemetry();
        }
        return ok;
    }

} // namespace

namespace MqttHandler
{

    void begin()
    {
        g_mqttConnected = false;
        g_lastMqttAttemptMs = 0;
        g_lastPublishMs = 0;
    }

    void loop()
    {
        if (!g_mqtt.enabled || g_mqtt.host.isEmpty())
        {
            if (g_mqttClient.connected())
                g_mqttClient.disconnect();
            g_mqttConnected = false;
            return;
        }

        if (!g_wifiConnected || WiFi.status() != WL_CONNECTED)
        {
            if (g_mqttClient.connected())
                g_mqttClient.disconnect();
            g_mqttConnected = false;
            return;
        }

        if (!g_mqttClient.connected())
        {
            uint32_t now = millis();
            if (now - g_lastMqttAttemptMs >= 8000UL || g_mqttReconnectRequested)
            {
                g_lastMqttAttemptMs = now;
                g_mqttReconnectRequested = false;
                connectNow();
            }
            return;
        }

        g_mqttClient.loop();
        g_mqttConnected = true;

        uint32_t now = millis();
        if (now - g_lastPublishMs >= 30000UL)
        {
            g_lastPublishMs = now;
            publishTelemetry();
        }
    }

    void requestReconnect()
    {
        g_mqttReconnectRequested = true;
    }

    bool isConnected()
    {
        return g_mqttConnected;
    }

} // namespace MqttHandler
