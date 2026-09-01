# ReefLamp - komendy flash

## 1) Firmware + LittleFS przez USB (pierwsze wgranie)

Podmien COM na Twoj port, np. COM7.

- Build + upload firmware (USB):
  C:\Windows\py.exe -m platformio run -e usb --project-dir c:\akwarium-reef\reefLamp --target upload --upload-port COM7

- Build + upload littlefs (USB):
  C:\Windows\py.exe -m platformio run -e usb --project-dir c:\akwarium-reef\reefLamp --target uploadfs --upload-port COM7

## 2) Szybki one-liner PowerShell (USB)

C:\Windows\py.exe -m platformio run -e usb --project-dir c:\akwarium-reef\reefLamp --target upload --upload-port COM7; C:\Windows\py.exe -m platformio run -e usb --project-dir c:\akwarium-reef\reefLamp --target uploadfs --upload-port COM7

## 3) OTA przez WiFi (po pierwszym wgraniu przez USB)

IP ustawione w platformio.ini [env:ota] -> upload_port = 192.168.0.160

- Upload firmware OTA:
  C:\Windows\py.exe -m platformio run -e ota --project-dir c:\akwarium-reef\reefLamp --target upload

- Upload littlefs OTA:
  C:\Windows\py.exe -m platformio run -e ota --project-dir c:\akwarium-reef\reefLamp --target uploadfs

## 4) One-liner OTA (build + upload firmware + littlefs)

C:\Windows\py.exe -m platformio run -e ota --project-dir c:\akwarium-reef\reefLamp --target upload; C:\Windows\py.exe -m platformio run -e ota --project-dir c:\akwarium-reef\reefLamp --target uploadfs
