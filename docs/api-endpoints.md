# ReefLamp API - mapowanie endpointow

## Glowne endpointy UI
- `GET /api/states`
- `GET /api/schedule`
- `GET /api/groups`
- `POST /api/set_groups`
- `GET /api/get_group?id=`
- `GET /api/update_group?...`
- `GET /api/set_channel?ch=&b=&t=`
- `GET /api/set_channel_times?ch=&on_h=&on_m=&off_h=&off_m=&tr=`
- `GET /api/all_on`
- `GET /api/all_off`
- `GET /api/schedule_apply`
- `GET /api/global_brightness?f=...|p=...`
- `GET /api/global_brightness_status`

## Wentylatory i temperatura
- `GET /api/fan_config`
- `GET /api/fan_state`
- `GET /api/temperature`
- `GET /api/set_fan_temp_threshold?temp=`
- `GET /api/set_fan_state?state=on|off`
- `GET /api/cover_fan_config`
- `GET /api/cover_fan_state`
- `GET /api/set_cover_fan_speed?speed=`
- `GET /api/set_cover_fan_cycle?enabled=&on_min=&off_min=`

## Energia
- `GET /api/energy_status`

## Efekty
- `GET /api/effects/moon/status`
- `POST /api/effects/moon/config`
- `POST /api/effects/moon/sync`
- `POST /api/effects/moon/apply`
- `GET /api/effects/storm/status`
- `POST /api/effects/storm/config`
- `POST /api/effects/storm/trigger`
- `GET /api/effects/clouds/status`
- `POST /api/effects/clouds/config`
- `POST /api/effects/clouds/trigger`

## WiFi i fallback AP
- `GET /api/wifi_status`
- `GET /api/wifi_config`
- `POST /api/wifi_config`
- `POST /api/wifi_reconnect`

## OTA update
- `GET /api/ota/status`
- `GET /api/ota` -> `405 Method Not Allowed`
- `POST /api/ota?type=firmware|fs` -> upload (`multipart/form-data`, plik `.bin`), po sukcesie restart.
  `type=firmware` (domyślnie) pisze do partycji aplikacji; `type=fs`/`filesystem`/`littlefs`/`spiffs` pisze
  do partycji LittleFS (odmontowuje ją przed zapisem, montuje z powrotem jeśli zapis się nie powiedzie).

## Debug
- `GET /api/debug/http_events`
- `GET /api/debug/events`
- `GET /api/debug/manual_status`
- `GET /api/debug/pwm_raw?ch=&level=`
- `GET /api/debug/heap`
- `GET /api/debug/config`
- `GET /api/debug/build`

## Health
- `GET /health` -> JSON status + metadane builda

## Factory reset
- `GET /api/factory_reset` -> `405 Method Not Allowed`
- `POST /api/factory_reset` -> usuwa konfiguracje i restartuje urzadzenie
