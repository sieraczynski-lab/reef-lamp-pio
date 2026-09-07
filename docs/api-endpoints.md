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
- `POST /api/ota` -> upload firmware (`multipart/form-data`, plik `.bin`), po sukcesie restart.
  Panel WWW jest wbudowany w firmware (`embedded_assets.h`) - nie ma osobnej partycji/uploadu do
  aktualizacji, jeden plik `.bin` aktualizuje wszystko naraz.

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

## Home Assistant - przykłady integracji

Podmień `192.168.0.160` na faktyczny adres lampy (albo ustaw rezerwację DHCP w routerze,
żeby się nie zmieniał). Wszystkie `rest_command` używają `GET` i parametrów w URL, bo tak
działają istniejące endpointy — nie trzeba wysyłać body.

### 1) Telemetria przez MQTT (najprostsze, dane już są publikowane co 30s)

Wymaga włączonego MQTT w panelu lampy (zakładka Status -> Sieć WiFi -> sekcja MQTT).
Domyślny topic bazowy to `reef/lamp` (ustawiany w tej samej zakładce).

```yaml
mqtt:
  sensor:
    - name: "ReefLamp Temperatura"
      state_topic: "reef/lamp/telemetry"
      value_template: "{{ value_json.temperature }}"
      unit_of_measurement: "°C"
      device_class: temperature

    - name: "ReefLamp Moc"
      state_topic: "reef/lamp/telemetry"
      value_template: "{{ value_json.power_w }}"
      unit_of_measurement: "W"
      device_class: power

    - name: "ReefLamp Energia dzienna"
      state_topic: "reef/lamp/telemetry"
      value_template: "{{ value_json.energy_daily_wh }}"
      unit_of_measurement: "Wh"
      device_class: energy
      state_class: total_increasing

    - name: "ReefLamp Energia całkowita"
      state_topic: "reef/lamp/telemetry"
      value_template: "{{ value_json.energy_total_wh }}"
      unit_of_measurement: "Wh"
      device_class: energy
      state_class: total_increasing

  binary_sensor:
    - name: "ReefLamp Online"
      state_topic: "reef/lamp/status"
      payload_on: "online"
      payload_off: "offline"
      device_class: connectivity
```

### 2) Sensory przez REST (dla danych, których nie ma w MQTT)

```yaml
rest:
  - resource: "http://192.168.0.160/api/energy_status"
    scan_interval: 60
    sensor:
      - name: "ReefLamp Moc (REST)"
        value_template: "{{ value_json.power_w }}"
        unit_of_measurement: "W"
        device_class: power

  - resource: "http://192.168.0.160/api/fan_state"
    scan_interval: 60
    sensor:
      - name: "ReefLamp Temperatura wentylatora"
        value_template: "{{ value_json.temperature }}"
        unit_of_measurement: "°C"
    binary_sensor:
      - name: "ReefLamp Wentylator"
        value_template: "{{ value_json.is_on }}"
        device_class: running

  - resource: "http://192.168.0.160/api/wifi_status"
    scan_interval: 300
    sensor:
      - name: "ReefLamp WiFi RSSI"
        value_template: "{{ value_json.rssi }}"
        unit_of_measurement: "dBm"
        device_class: signal_strength
```

### 3) Sterowanie przez rest_command

```yaml
rest_command:
  reeflamp_set_channel:
    url: "http://192.168.0.160/api/set_channel?ch={{ ch }}&b={{ brightness }}&t={{ transition | default(1.5) }}"
    method: get

  reeflamp_global_brightness:
    url: "http://192.168.0.160/api/global_brightness?p={{ percent }}&t={{ transition | default(1.5) }}"
    method: get

  reeflamp_all_on:
    url: "http://192.168.0.160/api/all_on"
    method: get

  reeflamp_all_off:
    url: "http://192.168.0.160/api/all_off"
    method: get

  reeflamp_schedule_apply:
    url: "http://192.168.0.160/api/schedule_apply"
    method: get

  reeflamp_storm_trigger:
    url: "http://192.168.0.160/api/effects/storm/trigger"
    method: post
```

Wywołanie z automatyzacji albo Developer Tools -> Actions:

```yaml
action: rest_command.reeflamp_set_channel
data:
  ch: 1
  brightness: 0.5
  transition: 2
```

`brightness` to zawsze wartość `0.0-1.0` (nie procent), `ch` to numer kanału `1-11`,
`transition` to sekundy (opcjonalny, domyślnie natychmiast jeśli pominięty w URL bez `default`).

### 4) Pełne światło (jasność + on/off) jako `light.template`

Łączy REST-owy sensor stanu z `rest_command` do sterowania — wzorzec do powielenia dla
każdego z 11 kanałów (zmień `ch=1` i nazwy encji).

```yaml
rest:
  - resource: "http://192.168.0.160/api/states"
    scan_interval: 15
    sensor:
      - name: "ReefLamp Kanał 1 Jasność"
        value_template: "{{ (value_json[0].brightness * 255) | round(0) }}"

light:
  - platform: template
    lights:
      reeflamp_kanal_1:
        friendly_name: "ReefLamp CH01"
        level_template: "{{ states('sensor.reeflamp_kanal_1_jasnosc') | int(0) }}"
        turn_on:
          action: rest_command.reeflamp_set_channel
          data:
            ch: 1
            brightness: "{{ (state_attr('light.reeflamp_kanal_1','brightness') or 255) / 255 }}"
            transition: 1.5
        turn_off:
          action: rest_command.reeflamp_set_channel
          data:
            ch: 1
            brightness: 0
            transition: 1.5
        set_level:
          action: rest_command.reeflamp_set_channel
          data:
            ch: 1
            brightness: "{{ brightness / 255 }}"
            transition: 1.5
```
