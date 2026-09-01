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
void applyScheduleNow();
void requestManualApply(bool immediate);
void setAllOffNow();
void setAllOnNow();
void updateMoonPhase();

String firmwareVersion();
String firmwareBuildTime();
String firmwareBoard();
