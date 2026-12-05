# 05 – Hardware

[← Home Assistant și MQTT](04-home-assistant-mqtt.md) · [README](../README.md) · [Următorul: Release și depanare →](06-release-si-depanare.md)

Pinii sunt luați din schema `led_controller.kicad_sch` și din netlist-ul de producție.

## Conectori

| Conector | Pin | Semnal |
|---|---|---|
| J1 (JST EH 3p) – butoane | 1 / 2 / 3 | GND / IN2 „jos” / IN1 „sus” |
| J2 (șurub) – alimentare | 1 / 2 | VCC 12–24 V / GND |
| J3 (șurub) – bandă digitală | 1 / 2 | VCC / DATA |
| J4 (șurub) – bandă clasică | 1 / 2 | GND / DIM- (drena MOSFET-ului) |
| J5 (JST EH 4p) – serial | 1 / 2 / 3 / 4 | 3V3 / TX / RX / GND |

Banda clasică se leagă cu `+` la VCC (J2 sau J3 pin 1) și `−` la **J4 pin 2 (DIM-)**. Banda digitală ia VCC și DATA de pe J3 și GND de pe J2 sau J4 pin 1.

## Pini ESP32-C3

| GPIO | Funcție | Note |
|---|---|---|
| 3 | LED de stare (LED2) | activ pe 1 |
| 4 | DATA bandă digitală | prin R10 470 Ω, RMT |
| 5 | Gate MOSFET Q1 | prin R13 220 Ω, R14 10 kΩ pull-down, LEDC |
| 6 | IN1 („sus”) | prin R12 100 Ω, pull-up intern |
| 7 | IN2 („jos”) | prin R11 100 Ω, pull-up intern |
| 9 | BOOT (S1) | ținut 10 s → AP de configurare |
| 20 / 21 | RXD0 / TXD0 | J5, log + programare |
| EN | reset (S2) | |

## Limite

- **MOSFET IRLR7843**, comandat direct din 3,3 V: ~4–5 A continuu (README-ul plăcii: până la 5 A). PWM implicit 1 kHz, 13 biți (14 biți nu pot da 100%: ieșirea s-ar stinge la maxim).
- **Banda digitală:** maxim 1000 de pixeli; un cadru durează ~30 µs/pixel (60 pixeli ≈ 2 ms). Banda e retrimisă la fiecare schimbare și, pentru siguranță, la fiecare 2 s.
- Curentul benzii digitale **nu trece prin placă** decât pe traseul VCC/GND al J3; la benzi mari alimentează banda direct din sursă și leagă doar DATA + GND la placă.

## Arhitectura firmware-ului

| Task | Ce face |
|---|---|
| I/O, la 10 ms (prioritate 5) | citește butoanele, rulează logica, scrie PWM-ul și trimite banda (asincron, prin RMT + bytes encoder, fără să blocheze) |
| Bucla Arduino | WiFi, MQTT, actualizări live în browser, salvarea stărilor (la 3 s după ultima schimbare), LED de stare |
| async_tcp | serverul web și WebSocket-ul |

Logica (`src/logic.*`) e aceeași ca la House Master și LED Dimmer, cu tipul nou `rgb` pentru banda digitală, și se testează pe PC (`test/host`).
