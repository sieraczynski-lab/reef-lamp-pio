#pragma once

#include <Arduino.h>

#include "config_manager.h"

extern DeviceState g_state;
extern WiFiConfig g_wifi;
extern MqttConfig g_mqtt;
extern volatile bool g_wifiReconnectRequested;
extern volatile bool g_mqttReconnectRequested;
extern bool g_apMode;
extern bool g_wifiConnected;

struct WifiScanEntry
{
    String ssid;
    int rssi = 0;
};
constexpr int kWifiScanMax = 10;
extern WifiScanEntry g_wifiScanResults[kWifiScanMax];
extern int g_wifiScanCount;
extern String g_staMacAddress;
extern int g_lastWifiStatus;

float clamp01(float x);
int clampInt(int x, int lo, int hi);
bool inWindow(int currentMin, int startMin, int endMin);
String minToHHMM(int m);
int hhmmToMin(const String &s);

int currentMinuteOfDay();
int currentDayMarker();
float estimatePowerW();

void logHttpEvent(const String &evt);

void saveConfigNow();
void setOE(bool disabled);
void setChannelOutput(int chIdx, float level);
void setCoverFanOutput(float level);
void setTempFanOutput(bool on);
void applyScheduleNow(float rampSeconds = 0.0f);
void requestManualApply(bool immediate);
void beginChannelTransition(int chIdx, float toLevelOutput, float durationS);
void setAllOffNow();
void setAllOnNow();
void updateMoonPhase();

String firmwareVersion();
String firmwareBuildTime();
String firmwareBoard();
