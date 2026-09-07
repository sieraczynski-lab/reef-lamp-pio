# ReefLamp - komendy flash

Panel WWW jest wbudowany w firmware (`src/embedded_assets.h`, generowany z `data/`) -
nie ma juz osobnej partycji/uploadu systemu plikow. Kazda zmiana w `data/` wymaga
przebudowania tego naglowka przed kompilacja firmware'u.

## 0) Po kazdej zmianie w data/ (HTML/JS/CSS)

C:\Windows\py.exe tools\generate_embedded_assets.py

## 1) Pierwsze wgranie przez USB

Podmien COM na Twoj port, np. COM7.

C:\Windows\py.exe -m platformio run -e usb --project-dir c:\akwarium-reef\reefLamp --target upload --upload-port COM7

## 2) OTA przez WiFi (po pierwszym wgraniu przez USB)

IP ustawione w platformio.ini [env:ota] -> upload_port = 192.168.0.160

C:\Windows\py.exe -m platformio run -e ota --project-dir c:\akwarium-reef\reefLamp --target upload

## 3) OTA przez zwykly HTTP upload (bez PlatformIO, np. z przegladarki)

Panel WWW -> zakladka Status -> karta "Aktualizacja OTA" -> wybierz firmware.bin -> Wgraj firmware.

Albo z linii komend:

curl -F "file=@.pio/build/usb/firmware.bin" http://<ip-lampy>/api/ota
