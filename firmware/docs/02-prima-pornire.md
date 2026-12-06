# 02 – Prima pornire

[← Instalare](01-instalare.md) · [README](../README.md) · [Următorul: Ieșiri și butoane →](03-iesiri-si-butoane.md)

## 1. AP-ul de configurare

La prima pornire placa nu știe nicio rețea și pornește un punct de acces propriu:

| | |
|---|---|
| Rețea WiFi | `LedController-XXXX` (ultimele 4 cifre din MAC) |
| Parolă | `ledcontroller` |
| Adresă | `http://192.168.4.1` |

Telefonul sau laptopul deschide de obicei interfața singur (captive portal). LED-ul de stare **clipește rar** (o dată pe secundă) în modul ăsta.

> **Butoanele merg de la început.** Implicit sunt active ambele ieșiri, iar IN1 ▲ / IN2 ▼ comandă împreună banda clasică (MOS) și banda digitală (PIX).

## 2. Rețeaua WiFi

În tabul **Rețea**: **Caută rețele** (sau scrii SSID-ul), parola, DHCP sau IP fix, și **Nume în rețea** (implicit `ledcontroller` → `http://ledcontroller.local`; dacă ai mai multe plăci, dă fiecăreia alt nume). **Salvează rețeaua** și confirmă repornirea.

Placa e doar pe WiFi. Dacă o pui pe SSID-ul de IoT, broker-ul MQTT trebuie să fie accesibil din rețeaua aceea.

## 3. Ieșirile

În tabul **Dispozitive → Ieșiri folosite** alegi **MOSFET**, **Digitală** sau **Ambele**, și setezi banda digitală. Detalii în [03 – Ieșiri și butoane](03-iesiri-si-butoane.md).

## 4. MQTT / Home Assistant

În tabul **MQTT**: activează, pune broker-ul (de obicei IP-ul Home Assistant, cu Mosquitto), utilizatorul și parola, **Salvează MQTT**. Nu e nevoie de repornire. Detalii în [04 – Home Assistant și MQTT](04-home-assistant-mqtt.md).

## Limba

Interfața pornește în **engleză**. Din **System → Language** alegi **Română**; setarea se salvează pe placă. Limba se aplică și numelor pe care placa le trimite în Home Assistant (senzorii de diagnostic, butonul Restart, numele efectelor). Automatizările care trimit efecte merg cu numele în oricare dintre cele două limbi.

## 5. Parolă pe interfață (opțional)

**Sistem → Parolă interfață**, utilizator `admin`. Se cere la interfață, la API și la actualizarea firmware-ului. În modul AP interfața e deschisă, ca să nu rămâi blocat dacă uiți parola.

## LED-ul de stare (LED2)

| LED | Înseamnă |
|---|---|
| Clipește rar (1 s) | Mod configurare / AP activ |
| Clipește repede | Nu are rețea |
| Scurt flash la 2 s | În rețea, dar MQTT nu e conectat |
| Aprins continuu | Totul în regulă |
| Stins, apoi pâlpâie repede | Ții apăsat BOOT; după 10 s poți elibera → repornește în AP |

Din **Sistem → LED de stare → Oprit** nu se mai aprinde deloc. Singura excepție e pâlpâitul după 10 s de BOOT ținut apăsat, ca să știi când să eliberezi.

LED3 e legat pe linia TX a serialului, care stă pe 1 în repaus, deci e aprins tot timpul și pâlpâie la log. Îl stingi din **Sistem → LED de pe TX → Stins**: firmware-ul oprește log-ul serial și ține linia pe 0. Când ai nevoie de log, îl repornești de acolo. Placa nou programată pornește cu log-ul activ până se încarcă setarea, deci LED3 se aprinde scurt la fiecare pornire. LED1 arată alimentarea de 3,3 V și nu poate fi stins din firmware.

## Ce se întâmplă când pică rețeaua

| Situație | Ce face placa |
|---|---|
| WiFi-ul lipsește 60 s | Pornește AP-ul `LedController-XXXX`. Reîncearcă WiFi-ul la fiecare 2 minute, cât timp nu e nimeni conectat la AP. |
| WiFi-ul revine | Se reconectează. AP-ul se oprește după 30 s, dacă nu e nimeni conectat la el. |
| Broker-ul MQTT nu răspunde | Reîncearcă la fiecare 5 s. |

În toate cazurile butoanele comandă luminile fără întrerupere.

## Revenire în modul de configurare

- Ține apăsat **BOOT** (S1) **10 secunde** cu placa pornită, sau
- din interfață: **Sistem → Mod configurare (AP)**.

Setările existente rămân. **Sistem → Resetare din fabrică** șterge tot și revine la ambele ieșiri active, cu butoanele implicite.
