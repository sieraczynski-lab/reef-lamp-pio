# Rekomendowane spektrum - reef mieszany (LPS + SPS + miękkie)

Ustalone 2026-09-04 na bazie realnego harmonogramu skopiowanego z produkcyjnej lampy
(zobacz `production-schedule-migration.md` dla oryginalnych wartości i godzin), z korektą
jasności poszczególnych kanałów pod kątem mieszanego zbiornika (LPS + SPS + trochę miękkich).

**To punkt startowy oparty na ogólnie przyjętych praktykach reefowych, nie naukowo
wykalibrowany pod konkretny PAR/głębokość tego zbiornika.** Obserwuj korale przez 1-2
tygodnie po zmianie (ekspansja polipów, brak recesji tkanki, kolor) i doreguluj w razie
potrzeby.

Godziny ON/OFF i czasy przejścia **zostają bez zmian** - zmienia się tylko jasność (%).

## Tabela

| CH | Kolor              | Było | Rekomendacja | Uzasadnienie |
|----|--------------------|------|--------------|--------------|
| 1  | Biały 7000K        | 20%  | **28%**      | Więcej wypełnienia - pomaga LPS/miękkim, nie gasi niebieskiego |
| 2  | Royal Blue 450nm   | 70%  | **65%**      | Koń roboczy fotosyntezy, zostaje wysoko |
| 3  | Cyan 470nm         | 40%  | **38%**      | Bez zmian, dobrze wypełnia |
| 4  | Blue 460nm         | 80%  | **65%**      | Razem z Royal Blue + Violet dawało za dużo skumulowanego niebieskiego |
| 5  | Deep/Far Red 730nm | 17%  | **12%**      | Niszowa rola w fotosyntezie, lekko obniżone |
| 6  | Violet 420nm       | 90%  | **72%**      | Najbardziej energetyczne pasmo obok UV/Purple - 90% to dużo dla wrażliwych LPS |
| 7  | Green 520nm        | 10%  | **12%**      | Bez zmian, filler |
| 8  | Purple 400nm       | 90%  | **72%**      | Jak Violet - bliskie UV, warto zejść |
| 9  | Red 620nm          | 10%  | **12%**      | Bez zmian |
| 10 | Amber 590nm        | 10%  | **12%**      | Bez zmian |
| 11 | UV 395nm           | 45%  | **18%**      | Największa zmiana - 45% to sporo, UV w nadmiarze to częsty powód recesji tkanki u LPS |

## Logika zmian

SPS dostaje to czego potrzebuje (mocny niebieski/fiolet), ale zdjęte są najbardziej
"agresywne" wysokoenergetyczne pasma (UV, Violet, Purple) z ekstremów, żeby dać LPS/miękkim
więcej komfortu - bez utraty charakterystycznego niebiesko-fioletowego wyglądu.

## Komendy zastosowania (podmień BASE)

```bash
BASE="http://192.168.0.153"
curl -s "$BASE/api/set_channel?ch=1&b=0.28&t=3"
curl -s "$BASE/api/set_channel?ch=2&b=0.65&t=3"
curl -s "$BASE/api/set_channel?ch=3&b=0.38&t=3"
curl -s "$BASE/api/set_channel?ch=4&b=0.65&t=3"
curl -s "$BASE/api/set_channel?ch=5&b=0.12&t=3"
curl -s "$BASE/api/set_channel?ch=6&b=0.72&t=3"
curl -s "$BASE/api/set_channel?ch=7&b=0.12&t=3"
curl -s "$BASE/api/set_channel?ch=8&b=0.72&t=3"
curl -s "$BASE/api/set_channel?ch=9&b=0.12&t=3"
curl -s "$BASE/api/set_channel?ch=10&b=0.12&t=3"
curl -s "$BASE/api/set_channel?ch=11&b=0.18&t=3"
```

Te wartości są też wpisane jako domyślne w `src/config_manager.cpp`
(`ConfigManager::setDefaults()`), więc świeże/zresetowane urządzenie startuje już z nimi.
