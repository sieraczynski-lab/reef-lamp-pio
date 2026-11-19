# ReefLamp API - mapowanie endpointow

Zweryfikowane 2026-09-12 bezposrednio w kodzie (`src/web_server_handler.cpp`) i na żywo na
działającej lampie. Adres lampy w przykładach: **`192.168.30.15`** (DHCP, sieć `dom_IoT`/VLAN 30)
— adres może się zmienić po restarcie; ustaw rezerwację DHCP w routerze albo używaj `reef-lamp.local`
(mDNS), żeby się nie zmieniał. Baza: `http://<ip-lampy>`.

Wszystkie odpowiedzi to `application/json`. Parametry oznaczone **[query]** idą w URL
(`?klucz=wartosc`) niezależnie od metody GET/POST. Parametry oznaczone **[form]** idą jako
`application/x-www-form-urlencoded` body (POST). Parametry oznaczone **[JSON body]** idą jako
`Content-Type: application/json` body — te trzy style NIE są zamienne, endpoint akceptuje tylko
jeden z nich (patrz przy każdej sekcji).

## Kanały i harmonogram (query params, GET)

- `GET /api/states` — stan wszystkich 11 kanałów: `[{id:"channel_N", state:"ON"/"OFF", brightness:0-1}]`
- `GET /api/schedule` — harmonogram wszystkich kanałów: `[{channel, brightness, timeOn:"HH:MM", timeOff:"HH:MM", transition:min}]`
- `GET /api/set_channel?ch=1-11&b=0-1&t=sekundy` — ustawia jasność kanału, `t` = czas płynnego przejścia (0 = natychmiast). Ustawia manualOverride na 10 min (patrz niżej).
- `GET /api/set_channel_times?ch=1-11&on_h=&on_m=&off_h=&off_m=&tr=minuty` — ustawia harmonogram kanału (godzina wł/wył + czas fade w minutach)
- `GET /api/all_on` — wszystkie kanały na 100% (globalBrightness=1.0), natychmiast
- `GET /api/all_off` — wszystkie kanały na 0% (globalBrightness=0.0), natychmiast
- `GET /api/schedule_apply` — kasuje ręczne nadpisania na wszystkich kanałach, ustawia globalBrightness=1.0, płynnie (2s) wraca do wartości z harmonogramu
- `GET /api/global_brightness?f=0-1|p=0-100&t=sekundy` — globalny mnożnik jasności (podaj `f` LUB `p`, nie oba); `t` = płynne przejście wszystkich kanałów naraz (bez `t` = natychmiast)
- `GET /api/global_brightness_status` — `{factor, percent, manual_pending, last_event:{counter, timestamp_ms, source}}`

**Uwaga o "ręcznym nadpisaniu":** `set_channel` ustawia `manualOverrideMs=teraz` na danym kanale —
przez kolejne 10 minut harmonogram automatyczny NIE zmieni tego kanału (chroni ręczną zmianę przed
natychmiastowym cofnięciem przez tick harmonogramu co 1s). `schedule_apply` czyści to nadpisanie od razu.

## Grupy kanałów (6 grup, `id` 1-6)

- `GET /api/groups` — lista wszystkich grup: `[{id, name, mask, brightness, timeOn, timeOff, transition}]`. `mask` to bitmaska kanałów (bit 0 = kanał 1, itd.)
- `GET /api/get_group?id=1-6` — szczegóły jednej grupy: `{id, name, mask, brightness, on_h, on_m, off_h, off_m, tr}`
- `GET /api/update_group?id=1-6&name=&mask=&brightness=0-100&on_h=&on_m=&off_h=&off_m=&tr=` — częściowa aktualizacja (podajesz tylko pola, które zmieniasz)
- `POST /api/set_groups` **[JSON body]** — nadpisuje WSZYSTKIE grupy naraz, body to tablica JSON: `[{name, mask, brightness, timeOn:"HH:MM", timeOff:"HH:MM", transition}, ...]` (do 6 elementów, w kolejności id 1-6)

## Wentylator chłodzenia (on/off, sterowany temperaturą)

- `GET /api/fan_config` — `{temp_threshold, current_state:0/1, mode:"on_off"}`
- `GET /api/fan_state` — bezpieczny do pollingu (bez efektów ubocznych): `{temperature, is_on, state:0/1}`
- `GET /api/temperature` — `{temperature}` (°C, czujnik DS18B20)
- `GET /api/set_fan_temp_threshold?temp=` — próg temperatury włączenia wentylatora
- `GET /api/set_fan_state?state=on|off` — ręczne wymuszenie stanu wentylatora

## Wentylator obudowy/pokrywy (PWM, GPIO4, tryb cykliczny)

- `GET /api/cover_fan_config` — `{speed:0-100, cycle_enabled, on_minutes, off_minutes, cycle_phase, cycle_remaining}`
- `GET /api/cover_fan_state` — `{speed, active, cycle_enabled}`
- `GET /api/set_cover_fan_speed?speed=0-100`
- `GET /api/set_cover_fan_cycle?enabled=0|1&on_min=1-60&off_min=1-60`

## Energia

- `GET /api/energy_status` — `{power_w, energy_wh_daily, energy_wh_total, energy_kwh_total}`. `power_w` to szacunek z krzywej PWL (p10/p50/p100 per kanał), nie pomiar rzeczywisty.

## Efekty (księżyc, burza, chmury)

Efekty **storm**/**clouds** mają identyczny kształt configu. Endpointy `config` przyjmują
**[form]** (`application/x-www-form-urlencoded`), NIE JSON.

- `GET /api/effects/moon/status` — `{enabled, active, intensity, channels_mask, night_start_min, night_end_min, transition_sec, phase, rise:"HH:MM", set:"HH:MM", last_sync}`
- `POST /api/effects/moon/config` **[form]**: `enabled=0|1&intensity=0-100&mask=&night_start=min&night_end=min&transition=0-120sek`
- `POST /api/effects/moon/sync` — wymusza przeliczenie fazy księżyca z aktualnej daty
- `POST /api/effects/moon/apply` — natychmiast przelicza harmonogram (uwzględniając efekt księżyca)
- `GET /api/effects/storm/status` / `GET /api/effects/clouds/status` — `{enabled, active, intensity, mask, days, duration_min, random, transition_sec, next_start_min, end_min, next_start:"HH:MM", end:"HH:MM", remaining_min}`
- `POST /api/effects/storm/config` / `POST /api/effects/clouds/config` **[form]**: `enabled=0|1&intensity=0-100&days=1-31&duration=1-120min&random=0|1&mask=&transition=0-120sek`
- `POST /api/effects/storm/trigger` / `POST /api/effects/clouds/trigger` — uruchamia efekt natychmiast (poza harmonogramem losowym)

Storm **podnosi** jasność (krótki błysk), clouds **obniża** (przyciemnienie) — to zamierzone,
odwrotne zachowanie.

## WiFi i sieć

- `GET /api/wifi_status` — `{mode:"sta"/"ap"/"offline", connected, ap_mode, ssid, ip, rssi}`
- `GET /api/wifi_config` — pełny config: `{configured, ssid, password:"********"|"" (zamaskowane), dhcp, static_ip, gateway, subnet, mqtt_enabled, mqtt_host, mqtt_port, mqtt_user, mqtt_password:"********"|"", mqtt_topic, mqtt_connected, ap_mode, connected}`
- `POST /api/wifi_config` **[JSON body]** — zapisuje WiFi+MQTT naraz: `{ssid, password, dhcp, static_ip, gateway, subnet, mqtt_enabled, mqtt_host, mqtt_port, mqtt_user, mqtt_password, mqtt_topic, apply_now}`. **Ważne:** pomiń pole `password`/`mqtt_password` w ogóle (nie wysyłaj pustego stringa), jeśli nie zmieniasz hasła — inaczej realnie je wyczyści (naprawiony bug z 2026-09-12, ale zasada dalej obowiązuje jako dobra praktyka). `apply_now` (domyślnie true) wymusza reconnect od razu.
- `POST /api/wifi_reconnect` — wymusza ponowną próbę połączenia WiFi+MQTT bez zmiany configu

## MQTT (osobne, węższe endpointy — patrz też WiFi wyżej, które ustawia te same pola)

- `GET /api/mqtt_status` — `{enabled, host, port, topic, connected}`
- `GET /api/mqtt_config` — `{enabled, host, port, user, password:"********"|"", topic}`
- `POST /api/mqtt_config` **[JSON body]**: `{enabled, host, port, user, password, topic}` — ta sama zasada: pomiń `password`, jeśli nie zmieniasz.

**Co faktycznie robi MQTT (jednokierunkowo, tylko publikacja):** po połączeniu z brokerem
publikuje `<topic>/status` = `"online"` (retained, LWT ustawia `"offline"` przy rozłączeniu) i co
30s `<topic>/telemetry` (JSON: `temperature, power_w, energy_daily_wh, energy_total_wh,
global_brightness, wifi_connected, ap_mode`). Domyślny `topic` to `reef/lamp`. **Nie odbiera**
komend przez MQTT (subskrypcja nie jest zaimplementowana) — sterowanie tylko przez HTTP API wyżej.
Bez TLS (`mqtt://`, nie `mqtts://`).

## OTA (aktualizacja firmware)

Panel WWW jest wbudowany w firmware (`embedded_assets.h`) — nie ma osobnej partycji/uploadu
systemu plików, jeden plik `.bin` aktualizuje wszystko naraz.

- `GET /api/ota/status` — `{in_progress, last_ok, written_bytes, last_file, last_error, version, build_time}`
- `GET /api/ota` → `405`, użyj POST
- `POST /api/ota` **[multipart/form-data]**, pole `file` = plik `.bin` — po sukcesie restart automatyczny (~400ms opóźnienia). Odpowiedź klienta na duży plik przez WiFi bywa timeoutem mimo że aktualizacja się powiodła — sprawdź `/api/debug/build`/`/health` po fakcie.

## Factory reset

- `GET /api/factory_reset` → `405`, użyj POST
- `POST /api/factory_reset` — czyści namespace `"cfg"` w NVS (WiFi, MQTT, harmonogram, wszystko poza fabrycznymi domyślnymi w kodzie) i restartuje. Urządzenie wraca do trybu AP (`ReefLamp-Setup-...`, hasło `reefsetup123`), bo dane WiFi też są w tym namespace.

## Debug i diagnostyka

- `GET /api/debug/http_events` — log ostatnich (do 64) zdarzeń HTTP: `{count, events:[...]}`
- `GET /api/debug/events` — `{manual_counter, manual_last_ms, manual_last_channel, manual_last_level, wifi_reconnect_requested, ap_mode, wifi_connected}`
- `GET /api/debug/manual_status` — wiek ręcznego nadpisania per kanał: `{channels:[{channel, override_age_ms, brightness}], global_factor}`
- `GET /api/debug/pwm_raw?ch=1-11&level=0-4095` — odczyt/zapis surowej wartości logicznej kanału (0-4095 = 0-100%, PO stronie logicznej, przed inwersją sprzętową kanałów 2-11). Bez `level` tylko odczyt.
- `GET /api/debug/heap` — `{free_heap, min_free_heap, max_alloc_heap}`
- `GET /api/debug/config` — `{global_brightness, fan_threshold, emergency_threshold, wifi_configured, wifi_ssid, ap_mode}`
- `GET /api/debug/build` — `{version, build_time, board, uptime_ms, wifi_mode}`

## `/health` (poza `/api/`, celowo — patrz niżej dlaczego)

`GET /health` — najbardziej kompletny status jednym zapytaniem, przydatny do monitoringu:

```
{
  ok, version, build_time, board, uptime_ms,
  sta_mac, ap_mac,                    // adresy MAC (STA MAC zapisany raz gdy STA bylo aktywne)
  last_wifi_status,                   // surowy wl_status_t z ostatniej proby polaczenia
  nvs: {used_entries, free_entries, total_entries, namespace_count},
  ap_mode, wifi_connected,
  time_synced, epoch, local_time,     // NTP - czy zegar jest zsynchronizowany
  free_heap, min_free_heap, max_alloc_heap,
  http_log_count, recent_http: [...],
  wifi_scan_count, wifi_scan: [{ssid, rssi}, ...]  // skan zrobiony raz przy starcie, czysty STA
}
```

Ten endpoint jest **poza `/api/`** celowo — podczas awarii WiFi z 2026-09-06/07 wszystkie ścieżki
pod `/api/` bywały niedostępne w trybie AP; `/health` (i `/wifiscan` niżej) zostały umieszczone
poza tym prefiksem, żeby diagnostyka przetrwała nawet gdyby to się powtórzyło.

## `/wifiscan` (poza `/api/`, jak wyżej)

`GET /wifiscan` — skanuje NA ŻĄDANIE (nie z cache jak `/health`'s `wifi_scan`) sieci widoczne z
obecnej lokalizacji: `{ok, count, networks:[{ssid, rssi, channel, enc}]}`. Działa też w trybie AP.

## Panel WWW

`GET /` i wszystkie zasoby statyczne (`app.js`, `apiClient.js`, `styles.css`, itd.) są wbudowane w
firmware i serwowane zawsze, również w trybie AP fallback, bez zależności od systemu plików.

---

## Home Assistant - przykłady integracji

Podmień `192.168.30.15` na faktyczny adres lampy (albo ustaw rezerwację DHCP, żeby się nie zmieniał).
`rest_command` niżej używają `GET` i parametrów w URL, bo tak działają te konkretne endpointy —
nie trzeba wysyłać body.

### 1) Telemetria przez MQTT (najprostsze, dane już są publikowane co 30s)

Wymaga włączonego MQTT w panelu lampy (zakładka Status → sekcja MQTT) — już skonfigurowane w tej
instalacji, wskazuje na RPi (`192.168.30.10`). Domyślny topic bazowy to `reef/lamp`.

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
  - resource: "http://192.168.30.15/api/energy_status"
    scan_interval: 60
    sensor:
      - name: "ReefLamp Moc (REST)"
        value_template: "{{ value_json.power_w }}"
        unit_of_measurement: "W"
        device_class: power

  - resource: "http://192.168.30.15/api/fan_state"
    scan_interval: 60
    sensor:
      - name: "ReefLamp Temperatura wentylatora"
        value_template: "{{ value_json.temperature }}"
        unit_of_measurement: "°C"
    binary_sensor:
      - name: "ReefLamp Wentylator"
        value_template: "{{ value_json.is_on }}"
        device_class: running

  - resource: "http://192.168.30.15/api/wifi_status"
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
    url: "http://192.168.30.15/api/set_channel?ch={{ ch }}&b={{ brightness }}&t={{ transition | default(1.5) }}"
    method: get

  reeflamp_global_brightness:
    url: "http://192.168.30.15/api/global_brightness?p={{ percent }}&t={{ transition | default(1.5) }}"
    method: get

  reeflamp_all_on:
    url: "http://192.168.30.15/api/all_on"
    method: get

  reeflamp_all_off:
    url: "http://192.168.30.15/api/all_off"
    method: get

  reeflamp_schedule_apply:
    url: "http://192.168.30.15/api/schedule_apply"
    method: get

  reeflamp_storm_trigger:
    url: "http://192.168.30.15/api/effects/storm/trigger"
    method: post
```

Wywołanie z automatyzacji albo Developer Tools → Actions:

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
  - resource: "http://192.168.30.15/api/states"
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
