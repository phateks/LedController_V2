# LED Controller V2 – firmware

Firmware propriu pentru placa **LED Controller V2** din acest repo (ESP32-C3-MINI-1, un MOSFET IRLR7843, ieșire de date pentru bandă adresabilă, două butoane). Are aceeași arhitectură și aceeași interfață web ca firmware-ul **House Master** și **LED Dimmer**, limitate la ce face placa.

Placa are **două ieșiri**, iar din interfață alegi pe care o folosești:

| Selecție | Ce merge |
|---|---|
| **MOSFET** | bandă clasică, o singură culoare, pe J4 (`DIM-`), cu dimming PWM |
| **Digitală** | bandă adresabilă WS2811 / WS2812B / SK6812 pe J3 (`DATA`), cu culoare și luminozitate |
| **Ambele** | amândouă în același timp, fiecare ca lumină separată în Home Assistant |

- Butoanele de pe J1 (IN1 ▲ / IN2 ▼) comandă luminile **local, pe placă**. Merg și fără rețea, MQTT sau Home Assistant. Implicit comandă toate ieșirile active împreună; din interfață poți da fiecărei ieșiri butoanele ei.
- Configurarea se face din **interfața web servită de placă**: rețea, MQTT, ieșiri, butoane, setările benzii. Nu e nevoie de recompilare.
- Fiecare ieșire apare automat în **Home Assistant** (MQTT discovery): banda clasică cu luminozitate, banda digitală cu luminozitate și culoare (RGB sau RGBW).

![Interfața – tabul Stare](docs/img/01-stare.png)

## Ce face

| Funcție | Pe scurt |
|---|---|
| MOSFET | PWM 100 – 20000 Hz, până la 13 biți. Curbă gamma, ieșire minimă și maximă. Poate fi și comutator simplu on/off. |
| Bandă digitală | 1 – 1000 de pixeli, WS2811 (800 kHz sau 400 kHz), WS2812/WS2812B, SK6812 RGBW, orice ordine a culorilor. Toată banda o singură lumină sau împărțită în segmente (fiecare cu lumina ei în HA, „împarte în X părți”), aprindere/stingere secvențială opțională (pixel cu pixel). Butoanele pot comanda toate luminile, câteva sau niciuna. Luminozitate maximă reglabilă (limitează curentul). |
| Butoane | 2 intrări pe J1. Apăsare scurtă = aprinde/stinge, apăsare lungă = dimming. Dimmer cu 2 butoane sau cu 1 buton. Butonul **Învață** recunoaște singur butonul apăsat. |
| Rețea | WiFi, DHCP sau IP fix. AP de configurare la prima pornire și când rețeaua lipsește 60 s. |
| Home Assistant | MQTT discovery: o `light` pe fiecare ieșire, plus IP, uptime, semnal WiFi, ieșirile folosite și un buton Restart. |
| Limbă | Interfața web în engleză (implicit) sau română, din **System → Language**. Numele entităților trimise în Home Assistant (diagnostic, Restart, efecte) urmează limba aleasă. |
| Întreținere | Backup/restaurare, actualizare firmware direct din release-urile GitHub (cu verificare SHA-256) sau din browser (OTA), parolă pe interfață, stare live, revenire la ultima stare (inclusiv culoarea) după pana de curent. |
| Release | Automat pe GitHub la fiecare tag `fw-v*`, cu `.bin` de actualizare și imagine completă pentru plăci noi. |

## Pornire rapidă

1. **Pune firmware-ul** pe placă cu un adaptor USB-serial pe J5: din release cu `-factory.bin` (fără compilare), sau `pio run -e led_controller -t upload` din acest folder ([detalii](docs/01-instalare.md)).
2. **Conectează-te la AP-ul plăcii** `LedController-XXXX` (parola `ledcontroller`). Interfața se deschide singură, sau mergi la `http://192.168.4.1`.
3. În tabul **Rețea** alege WiFi-ul și salvează. Placa repornește în rețeaua ta, la `http://ledcontroller.local` ([detalii](docs/02-prima-pornire.md)).
4. În tabul **Dispozitive** alege **Ieșiri folosite** și, pentru banda digitală, numărul de pixeli, tipul cipului și ordinea culorilor ([detalii](docs/03-iesiri-si-butoane.md)).
5. În tabul **MQTT** pune broker-ul. Placa apare singură în Home Assistant.

## Documentație

| Ghid | Conține |
|---|---|
| [01 – Instalare](docs/01-instalare.md) | Din release fără compilare, cu PlatformIO, prin rețea (OTA), teste pe PC |
| [02 – Prima pornire](docs/02-prima-pornire.md) | AP de configurare, WiFi, MQTT, parolă, ce se întâmplă când pică rețeaua, reset |
| [03 – Ieșiri și butoane](docs/03-iesiri-si-butoane.md) | Selecția MOSFET / digitală / ambele, setările benzii, dimming, butoane |
| [04 – Home Assistant și MQTT](docs/04-home-assistant-mqtt.md) | Entitățile create, topicurile, comenzile (inclusiv culoare) |
| [05 – Hardware](docs/05-hardware.md) | Conectori, pini, LED-uri, arhitectura firmware-ului |
| [06 – Release și depanare](docs/06-release-si-depanare.md) | Cum publici o versiune nouă, probleme frecvente |

## Structura proiectului

```
platformio.ini     mediile led_controller (serial, J5) și led_controller_ota (rețea)
src/hw_map.*       ieșirile și intrările fizice (MOS, PIX, IN1-2)
src/hal.*          butoane (filtrare 30 ms) + PWM LEDC + bandă digitală (RMT) + LED de stare
src/logic.*        dimmere, comutatoare, bandă RGB (comun cu House Master, testabil pe PC)
src/config*.cpp    configurație JSON + validare + valori implicite
src/storage.cpp    LittleFS (/config.json) + NVS (stări)
src/net.*          WiFi / AP de configurare + captive portal + mDNS
src/mqtt.*         MQTT + Home Assistant discovery
src/web.*          server web, API REST, WebSocket live, OTA
src/ghupdate.*     actualizare din release-urile GitHub (caută / instalează)
src/main.cpp       taskul I/O (10 ms) + bucla principală + LED de stare
web/index.html     interfața (inclusă automat în firmware la compilare)
test/host/         teste unitare pe PC
docs/              documentația și capturile de ecran
```

Workflow-ul de release e în rădăcina repo-ului: `.github/workflows/firmware-release.yml`.
