# Ratunek migracji lampy produkcyjnej - 2026-09-06

## Co się stało

1. Wgraliśmy reefLamp na lampę produkcyjną (`192.168.0.55`, wcześniej ESPHome) przez
   `esphome upload` - OTA się udało, lampa uruchomiła własny hotspot `ReefLamp-Setup-XXXX`
   (jak zaplanowano, bo dane WiFi ESPHome i reefLamp żyją w osobnych przestrzeniach NVS).
2. Próby skonfigurowania WiFi przez panel w trybie AP (i DHCP, i statyczny IP) kończyły się
   powrotem do trybu AP. Po drodze zauważyliśmy, że w trybie AP wszystkie endpointy `/api/*`
   (nawet proste GET-y jak `/api/wifi_status`) zwracały `{"ok":false,"error":"not found"}`,
   mimo że strona główna i zasoby statyczne ładowały się normalnie. **Przyczyna nieustalona
   ostatecznie** (podejrzenie: niestabilność stosu WiFi/AsyncWebServer przy wielokrotnym
   przełączaniu AP→STA→AP w krótkim czasie) - w trybie STA (potwierdzone niżej) wszystkie
   endpointy działają poprawnie, więc nie jest to trwały defekt kodu tras.
3. W międzyczasie użytkownik zgłosił dwa poważne błędy portu, oba spowodowane tą samą
   przyczyną: **kanały 2-11 (index 1-10) sterownika PCA9685 są sprzętowo odwrócone**
   (`inverted: true` w oryginalnym `oswietlenie/esphome/main.yaml` dla `pwm_channel_1`
   przez `pwm_channel_10`; tylko `pwm_channel_0` = CH1 nie jest odwrócony). Port tego nie
   uwzględniał:
   - Ściemnianie/rozjaśnianie działało odwrotnie na wszystkich kanałach poza CH1.
   - Poprawka bezpieczeństwa z 2026-09-04 (zerowanie rejestrów PCA9685 przy starcie, dopóki
     WiFi/harmonogram się nie ustabilizuje) pisała surowe zero do rejestru - dla odwróconych
     kanałów rejestr=0 to PEŁNA jasność, nie wyłączone! Efekt: lampa świeciła pełną mocą
     mimo braku WiFi, dokładnie ten sam objaw co w starym `oswietlenie`, tyle że z innej,
     nowo wprowadzonej przyczyny.

## Poprawki wprowadzone w `src/main.cpp`

- `kChannelInverted[CHANNEL_COUNT]` - `{false, true×10}` (CH1 nie odwrócony, CH2-CH11 tak).
- `setChannelOutput()` inwertuje (`1.0f - driven`) na samym końcu, po floorze migotania,
  tylko dla kanałów z `kChannelInverted[chIdx]==true` - logiczna wartość w
  `g_state.outputLevels[]` (i tym samym UI, krzywe mocy p10/p50/p100) zostaje bez zmian.
- Pętla zerująca przy starcie (`setup()`) używa teraz `setChannelOutput(i, 0.0f)` zamiast
  surowego `g_pca.setPWM(i, 0, 0)`, więc respektuje inwersję i faktycznie gasi wszystkie
  kanały, nie tylko CH1.

## Tymczasowy blok "binarki ratunkowej" w `setup()`

Ponieważ panel WiFi w trybie AP zawodził, a `load()` i tak już mógł odczytać z NVS
niepełne/błędne dane z nieudanych prób w panelu, `setup()` ma teraz (zaraz po
`ConfigManager::load()`) blok, który **wymusza** znane dobre dane WiFi bezpośrednio,
niezależnie od NVS:

```
SSID: domowa
Hasło: bikerek760611
Tryb: statyczny IP
IP: 192.168.0.55
Brama: 192.168.0.1
Maska: 255.255.255.0
```

Ten blok jest oznaczony komentarzem `TYMCZASOWA BINARKA RATUNKOWA` w `main.cpp` i **należy
go usunąć** (przywracając czysty `ConfigManager::load()` bez wymuszenia) w kolejnym patchu,
gdy lampa będzie już stabilnie w sieci - w przeciwnym razie każda zmiana WiFi przez panel
zostanie nadpisana z powrotem tymi wartościami przy następnym restarcie.

## Walidacja na zapasowym ESP (przed wysłaniem na produkcję)

Wgrane przez USB na zapasowy ESP (COM4), zweryfikowane na żywo:
- Boot → WiFi STA połączone na `192.168.0.55` w ~3.4s (statyczny IP, zgodnie z wymuszeniem).
- `GET /api/wifi_config`, `/api/wifi_status`, `/api/states` - wszystkie odpowiadają poprawnie
  w trybie STA (potwierdza, że problem "not found" w trybie AP nie jest ogólnym defektem
  routingu, tylko czymś specyficznym dla trybu AP/przełączania).
- `/api/states` pokazuje jasności zgodne z wgranymi domyślnymi (0.28/0.65/0.38/0.65/...).

**Uwaga:** ten sam zapasowy ESP ma teraz zapisane `192.168.0.55` - trzeba go odłączyć od
zasilania przed/podczas uruchamiania lampy produkcyjnej, żeby uniknąć konfliktu IP.

## Jak wgrać na lampę produkcyjną (z innego komputera, np. laptopa)

Lampa produkcyjna jest teraz w trybie AP: SSID `ReefLamp-Setup-XXXX`, hasło `reefsetup123`,
panel/API pod `192.168.4.1`.

1. Skopiuj plik binarki na komputer, z którego będziesz wgrywać:
   `C:\akwarium-reef\reefLamp\.pio\build\usb\firmware.bin` (1 453 952 bajtów, build
   2026-09-06 z poprawką inwersji + wymuszonym WiFi).
2. Podłącz ten komputer do sieci `ReefLamp-Setup-XXXX`.
3. Wgraj przez HTTP OTA (nie wymaga PlatformIO):

   ```
   curl -F "file=@firmware.bin" http://192.168.4.1/api/ota
   ```

   (Jeśli `curl` przez WiFi timeoutuje czekając na odpowiedź - to normalne przy większym
   pliku, aktualizacja i tak się kończy powodzeniem po stronie urządzenia; patrz
   `flash-commands.md`.)

4. Lampa zrestartuje się i - dzięki wymuszonemu blokowi WiFi - połączy się bezpośrednio z
   siecią domową na `192.168.0.55`, bez przechodzenia przez panel AP.
5. Sprawdź: `curl http://192.168.0.55/api/states` oraz `curl http://192.168.0.55/api/wifi_status`.

## Druga runda: poprawne dane WiFi zaszyte w firmware, a i tak wraca do AP

Po wgraniu powyższej binarki na lampę produkcyjną: poprawka inwersji kanałów **potwierdzona
na żywo** (ściemnianie/rozjaśnianie działa poprawnie na wszystkich kanałach, brak migotania).
Ale WiFi nadal nie łączy się z siecią domową - lampa nadal wystawia tylko AP, mimo że dokładnie
te same dane (SSID/hasło/IP/brama/maska) zostały już zweryfikowane jako poprawne na zapasowym
ESP (połączenie w ~3.4s).

**Wniosek:** to nie jest zła nazwa/hasło - to ten sam fizyczny sprzęt, w tej samej lokalizacji,
który łączył się bez problemu pod ESPHome przez miesiące. Różnica jest w kodzie: `connectSta()`
robiła tylko JEDNĄ próbę (15s) i trwale poddawała się do końca danego rozruchu, podczas gdy
komponent WiFi ESPHome próbuje dużo bardziej wytrwale (retry z backoffem, bez trwałego
poddawania się). Przy sygnale na granicy zasięgu (prawdopodobne przy fizycznej lokalizacji
akwarium) jedna próba może się nie udać tam, gdzie kolejna by się udała - to zresztą spójne z
oryginalnym zgłoszeniem sprzed dwóch dni ("w oswietlenie po awarii prądu czasem nie mógł się
połączyć z WiFi").

**Poprawka w `main.cpp`:** `connectSta()` teraz próbuje do 4 razy (pełny `WiFi.disconnect()` +
150ms + `WiFi.begin()` + 15s oczekiwania, powtórzone), zamiast poddawać się po jednej próbie.
Dotyczy zarówno rozruchu (`setup()`) jak i ręcznego "Połącz ponownie" w panelu (obie ścieżki
wołają tę samą funkcję). W najgorszym razie rozruch może teraz trwać do ~60s zanim urządzenie
przejdzie do trybu AP - to bezpieczne, bo wyjścia PCA9685 pozostają zablokowane/wygaszone przez
cały ten czas (poprawka z 2026-09-04).

Zbudowane i zweryfikowane na zapasowym ESP ponownie (łączy się nadal w ~3.4s, bez regresji przy
normalnym, udanym pierwszym połączeniu). **Plik binarki jest ten sam co wcześniej**
(`.pio/build/usb/firmware.bin`), tylko treść została zaktualizowana - trzeba wgrać go ponownie
przez `curl -F "file=@firmware.bin" http://192.168.4.1/api/ota` (lampa nadal w trybie AP).

## Do zrobienia po potwierdzeniu, że lampa stabilnie działa na `192.168.0.55`

- Usunąć blok "TYMCZASOWA BINARKA RATUNKOWA" z `setup()` w `main.cpp`, przywracając zwykłe
  `ConfigManager::load()` bez wymuszenia, i wgrać czysty build (przez zwykłe `/api/ota` -
  ArduinoOTA/reefLamp już wtedy nie potrzebuje AP ani ESPHome).
- Zdecydować czy w ogóle warto dalej dochodzić przyczyny "`/api/` zwraca not found w trybie
  AP" - z wymuszonym WiFi lampa produkcyjna prawdopodobnie nigdy więcej nie będzie musiała
  wchodzić w tryb AP, więc to niska priorytetowo, ale warto pamiętać na przyszłość (np. gdyby
  ktoś kiedyś zrobił factory_reset i utknął w trybie AP ponownie).
