# 06 – Release și depanare

[← Hardware](05-hardware.md) · [README](../README.md)

## Release

Release-urile se fac automat cu GitHub Actions (`.github/workflows/firmware-release.yml`, în rădăcina repo-ului):

```bash
git tag fw-v1.0.1
git push origin fw-v1.0.1
```

Workflow-ul ia versiunea din tag, rulează testele de pe PC, compilează `led_controller`, face imaginea completă și publică **Firmware 1.0.1** cu:

| Fișier | Pentru |
|---|---|
| `led_controller-1.0.1.bin` | Actualizare: **Sistem → Actualizare firmware** sau OTA |
| `led_controller-1.0.1-factory.bin` | Placă nouă, prin J5, la adresa `0x0` |
| `SHA256SUMS.txt` | Sumele de control |

Compilare de probă fără release: **Actions → Firmware release → Run workflow**. Versiunea din interfață și din HA vine din tag; `FW_VERSION` din `src/app.h` contează doar la compilările locale.

## Depanare

| Problemă | Ce verifici |
|---|---|
| esptool nu se conectează | TX ↔ RX încrucișate, adaptor pe 3,3 V, GND comun. Intră manual în programare: ține **BOOT** (S1), apasă **EN** (S2), eliberează BOOT. |
| Nu apare nimic în monitor după upload | Apasă **EN**. Viteza e 115200. |
| Nu găsesc AP-ul `LedController-XXXX` | LED-ul de stare trebuie să clipească rar. Dacă clipește repede, placa are o rețea salvată: așteaptă 60 s sau ține BOOT 10 s. |
| Semnal WiFi slab | Vezi **Semnal WiFi** în HA: sub −75 dBm e la limită. Antena modulului (capătul fără ecran) nu trebuie acoperită de metal sau de cupru pe PCB-ul de dedesubt. |
| Placa nu apare în HA | Bara de sus trebuie să arate **MQTT conectat**; broker-ul trebuie să fie accesibil din rețeaua IoT. |
| Banda digitală nu aprinde | **Sistem → Hardware**: GPIO4 trebuie să arate „N pixeli”. Verifică tipul cipului (WS2811 vs WS2812), săgeata de pe bandă (datele intră pe capătul „DI”) și GND-ul comun. |
| Culorile sunt inversate | Schimbă **Ordine culori** (GRB / RGB / BRG …). |
| Primul pixel pâlpâie / culori aleatorii | Fir de date prea lung sau fără GND comun. Scurtează-l; la benzi de 5 V poate ajuta un level-shifter 3,3 → 5 V. |
| Doar o parte din bandă se aprinde | **Număr de pixeli** prea mic. |
| Banda clasică nu aprinde | Ieșirea **MOSFET** trebuie să fie activă; banda se leagă cu `−` la **DIM-** (J4 pin 2), nu la GND. |
| Banda clasică pâlpâie la luminozitate mică | Ridică **Ieșire minimă** la 2–5%. |
| Banda clasică „cântă” | Schimbă **Frecvența PWM** (ex. 2000–4000 Hz). |
| Butonul nu face nimic | Tabul **Stare → Butoane**: intrarea se aprinde galben? Dacă nu, cablajul (buton între pin 2/3 și pin 1 al J1). Dacă da, verifică în **Dispozitive** pe ce ieșire e pus. |
| După pana de curent nu revine | Bifează **Revine la ultima stare**. Starea se salvează la 3 s după ultima schimbare. |
