# 01 – Instalare

[← Înapoi la README](../README.md) · [Următorul: Prima pornire →](02-prima-pornire.md)

| Variantă | Când | Ce îți trebuie |
|---|---|---|
| [A. Din release (fără compilare)](#a-din-release-fără-compilare) | Placă nouă, vrei doar să meargă | Browser (Chrome/Edge) + adaptor USB-serial 3,3 V |
| [B. Compilezi și încarci cu PlatformIO](#b-compilezi-și-încarci-cu-platformio) | Modifici codul | VS Code + PlatformIO + adaptor USB-serial |
| [C. Actualizare prin rețea (OTA)](#c-actualizare-prin-rețea-ota) | Placa are deja firmware-ul și e în rețea | Browser sau PlatformIO |

Configurația (rețea, MQTT, ieșiri, butoane) se păstrează la orice actualizare. E salvată separat, în memoria plăcii.

## Conectarea adaptorului (A și B)

Placa nu are USB. Programarea și log-ul merg pe **J5** (UART0), cu un adaptor USB-serial pe **3,3 V** (CP2102, CH340, FT232 etc.):

| J5 | Adaptor |
|---|---|
| 1 – 3V3 | 3V3 (sau lasă-l neconectat și alimentează placa din J2 cu 12/24 V) |
| 2 – TX | RX |
| 3 – RX | TX |
| 4 – GND | GND |

TX și RX se încrucișează. Nu folosi un adaptor setat pe 5 V la pinii de date.

**Modul de programare:** ține apăsat **BOOT** (S1), apasă și eliberează **EN** (S2, reset), apoi eliberează BOOT. Placa rămâne în bootloader până la următorul reset. După scriere apasă din nou **EN**.

---

## A. Din release (fără compilare)

1. Pe GitHub, la **Releases**, deschide ultimul **Firmware x.y.z** și descarcă `led_controller-x.y.z-factory.bin`.
2. Pune placa în modul de programare (mai sus).
3. Deschide <https://espressif.github.io/esptool-js/> în Chrome sau Edge, apasă **Connect** și alege portul adaptorului.
4. La **Flash Address** pune `0x0`, alege fișierul `-factory.bin`, apoi **Program**.
5. Apasă **EN**.

Din linia de comandă, același lucru:

```bash
esptool --chip esp32c3 write-flash 0x0 led_controller-x.y.z-factory.bin
```

> `-factory.bin` conține bootloader-ul, tabelul de partiții și aplicația și se scrie **doar** la `0x0`. Fișierul fără `-factory` e numai aplicația: e pentru actualizări (varianta C).

---

## B. Compilezi și încarci cu PlatformIO

Platforma e **pioarduino 55.03.35** (Arduino-ESP32 3.3.5), aceeași ca la House Master și LED Dimmer, fixată în `platformio.ini`.

| Mediu | Ce face la upload |
|---|---|
| `led_controller` | Încarcă prin adaptorul serial de pe J5 |
| `led_controller_ota` | Trimite firmware-ul prin rețea, la `http://ledcontroller.local/update` |

Din folderul `firmware/`, cu placa în modul de programare:

```bash
pio run -e led_controller -t upload
pio device monitor
```

`scripts/embed_web.py` comprimă `web/index.html` în `src/web_index.h` la fiecare compilare. Fișierul generat nu se pune în git.

În log apare:

```
[sys] LED Controller 1.0.0
[cfg] no config, using defaults (MOS dimmer + digital strip, IN1 up / IN2 down)
[pix] 60 x ws2811, order GRB, 180 bytes
[hw] MOS on (PWM 1000 Hz, 13 bit) | PIX on
[net] setup AP 'LedController-91C4' started (pass 'ledcontroller') -> http://192.168.4.1
```

`PIX EROARE` înseamnă că driverul RMT al benzii digitale nu a pornit. Restul plăcii merge normal.

---

## C. Actualizare prin rețea (OTA)

1. **Direct de pe GitHub (cel mai simplu):** interfața plăcii → **Sistem → Actualizare firmware** → **Caută actualizare**. Dacă e un release mai nou, apare cu lista de modificări și butonul **Actualizează la x.y.z**. Placa descarcă singură `led_controller-x.y.z.bin` din release prin HTTPS, verifică SHA-256-ul publicat de GitHub, îl scrie și repornește. Dacă descărcarea se întrerupe sau amprenta nu se potrivește, rămâne firmware-ul vechi. Cu **Reinstalează** pui din nou ultimul release (și dintr-o versiune locală `-local` mai nouă). Placa trebuie să aibă acces la internet.
1. **Din browser, manual:** aceeași secțiune → **Încarcă manual un fișier .bin** → `led_controller-x.y.z.bin` din release sau `.pio/build/led_controller/firmware.bin` din compilarea ta. Placa repornește singură.
2. **Din PlatformIO:** `pio run -e led_controller_ota -t upload`. Dacă `ledcontroller.local` nu se rezolvă, ai alt nume de placă sau ai pus parolă pe interfață, modifică `upload_command` în `platformio.ini` (IP-ul plăcii, `-u admin:PAROLA`). Nu da commit cu parola.

---

## Teste pe PC

Logica (butoane, dimming, culoare) și validarea configurației se testează fără placă:

```bash
g++ -std=c++17 -I src -I .pio/libdeps/led_controller/ArduinoJson/src test/host/test_main.cpp \
    src/logic.cpp src/hw_map.cpp src/config_json.cpp -o lctest
./lctest
```

Calea spre ArduinoJson există după prima compilare cu PlatformIO. Aceleași teste rulează automat la fiecare release.
