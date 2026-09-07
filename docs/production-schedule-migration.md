# Migracja harmonogramu z produkcyjnej lampy (oswietlenie/ESPHome)

Dane pobrane z działającej produkcyjnej lampy (`192.168.0.55`, stary firmware `oswietlenie`)
2026-09-04, przez jej wbudowane REST API (te same endpointy co reefLamp).

Te same wartości są już wpisane jako domyślne w `src/config_manager.cpp`
(`ConfigManager::setDefaults()`) i `src/config_manager.h` — świeże, nieskonfigurowane
urządzenie reefLamp (pusta partycja NVS) startuje z nimi automatycznie. Ten plik służy
do **ręcznego zastosowania** tych samych wartości na już skonfigurowanym urządzeniu
(np. po testach, po `factory_reset`, albo na innym egzemplarzu), gdzie NVS ma już coś
innego zapisanego i domyślne wartości z kodu się nie zastosują same.

## Harmonogram kanałów

| CH | Jasność | ON    | OFF   | Przejście |
|----|---------|-------|-------|-----------|
| 1  | 20%     | 14:00 | 20:00 | 90 min    |
| 2  | 70%     | 12:15 | 22:00 | 120 min   |
| 3  | 40%     | 12:20 | 22:00 | 120 min   |
| 4  | 80%     | 12:25 | 22:00 | 120 min   |
| 5  | 17%     | 12:10 | 22:00 | 120 min   |
| 6  | 90%     | 12:05 | 22:00 | 120 min   |
| 7  | 10%     | 14:20 | 19:40 | 90 min    |
| 8  | 90%     | 12:00 | 22:00 | 120 min   |
| 9  | 10%     | 14:00 | 20:00 | 90 min    |
| 10 | 10%     | 14:10 | 19:50 | 90 min    |
| 11 | 45%     | 13:00 | 21:00 | 120 min   |

## Inne ustawienia różne od domyślnych

- Próg wentylatora: **40°C** (domyślnie w reefLamp było 35°C)
- Efekt księżyca: intensywność **8%**, maska kanałów **174** (binarnie: kanały 2, 3, 4, 6, 8) — wyłączony (`enabled=0`), ale ustawienia zachowane na przyszłość

## Bez zmian względem domyślnych (nie trzeba kopiować)

Grupy (puste), burza, chmury, wentylator obudowy, jasność globalna (100%), krzywe kalibracji
mocy (p10/p50/max W) i próg awaryjny 75°C — te dwie ostatnie nie są w ogóle wystawione przez
API starego systemu, ale pokrywają się z domyślnymi wartościami w reefLamp.

## Komendy do zastosowania (podmień `BASE` na adres docelowego urządzenia)

```bash
BASE="http://192.168.0.153"

# CH1: 20%, 14:00-20:00, tr=90
curl -s "$BASE/api/set_channel_times?ch=1&on_h=14&on_m=0&off_h=20&off_m=0&tr=90"
curl -s "$BASE/api/set_channel?ch=1&b=0.20&t=0"

# CH2: 70%, 12:15-22:00, tr=120
curl -s "$BASE/api/set_channel_times?ch=2&on_h=12&on_m=15&off_h=22&off_m=0&tr=120"
curl -s "$BASE/api/set_channel?ch=2&b=0.70&t=0"

# CH3: 40%, 12:20-22:00, tr=120
curl -s "$BASE/api/set_channel_times?ch=3&on_h=12&on_m=20&off_h=22&off_m=0&tr=120"
curl -s "$BASE/api/set_channel?ch=3&b=0.40&t=0"

# CH4: 80%, 12:25-22:00, tr=120
curl -s "$BASE/api/set_channel_times?ch=4&on_h=12&on_m=25&off_h=22&off_m=0&tr=120"
curl -s "$BASE/api/set_channel?ch=4&b=0.80&t=0"

# CH5: 17%, 12:10-22:00, tr=120
curl -s "$BASE/api/set_channel_times?ch=5&on_h=12&on_m=10&off_h=22&off_m=0&tr=120"
curl -s "$BASE/api/set_channel?ch=5&b=0.17&t=0"

# CH6: 90%, 12:05-22:00, tr=120
curl -s "$BASE/api/set_channel_times?ch=6&on_h=12&on_m=5&off_h=22&off_m=0&tr=120"
curl -s "$BASE/api/set_channel?ch=6&b=0.90&t=0"

# CH7: 10%, 14:20-19:40, tr=90
curl -s "$BASE/api/set_channel_times?ch=7&on_h=14&on_m=20&off_h=19&off_m=40&tr=90"
curl -s "$BASE/api/set_channel?ch=7&b=0.10&t=0"

# CH8: 90%, 12:00-22:00, tr=120
curl -s "$BASE/api/set_channel_times?ch=8&on_h=12&on_m=0&off_h=22&off_m=0&tr=120"
curl -s "$BASE/api/set_channel?ch=8&b=0.90&t=0"

# CH9: 10%, 14:00-20:00, tr=90
curl -s "$BASE/api/set_channel_times?ch=9&on_h=14&on_m=0&off_h=20&off_m=0&tr=90"
curl -s "$BASE/api/set_channel?ch=9&b=0.10&t=0"

# CH10: 10%, 14:10-19:50, tr=90
curl -s "$BASE/api/set_channel_times?ch=10&on_h=14&on_m=10&off_h=19&off_m=50&tr=90"
curl -s "$BASE/api/set_channel?ch=10&b=0.10&t=0"

# CH11: 45%, 13:00-21:00, tr=120
curl -s "$BASE/api/set_channel_times?ch=11&on_h=13&on_m=0&off_h=21&off_m=0&tr=120"
curl -s "$BASE/api/set_channel?ch=11&b=0.45&t=0"

# Prog wentylatora = 40C
curl -s "$BASE/api/set_fan_temp_threshold?temp=40"

# Ksiezyc: intensity=8, mask=174 (bez wlaczania)
curl -s -X POST "$BASE/api/effects/moon/config" \
  -H "Content-Type: application/x-www-form-urlencoded" \
  -d "intensity=8&mask=174"

# Zastosuj harmonogram od razu (czysci reczny override, zeby wszystko
# odzwierciedlalo nowe wartosci natychmiast, bez czekania na 10-minutowe okno)
curl -s "$BASE/api/schedule_apply"
```

## Weryfikacja

```bash
curl -s "$BASE/api/states"
curl -s "$BASE/api/fan_config"
curl -s "$BASE/api/effects/moon/status"
```
