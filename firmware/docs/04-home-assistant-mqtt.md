# 04 – Home Assistant și MQTT

[← Ieșiri și butoane](03-iesiri-si-butoane.md) · [README](../README.md) · [Următorul: Hardware →](05-hardware.md)

## Ce apare în Home Assistant

Cu MQTT activat, placa se înregistrează singură (MQTT discovery) ca un singur device:

| Entitate | Tip | Note |
|---|---|---|
| Banda clasică (dimmer) | `light` | luminozitate 0–255 |
| Banda clasică (comutator) | `light` sau `switch` | după alegerea din editor |
| Banda digitală | `light` | luminozitate + culoare `rgb` (sau `rgbw` la SK6812); la benzile alb cald + rece: luminozitate + temperatură de culoare (`color_temp`) |
| IP, Uptime, Semnal WiFi | `sensor` (diagnostic) | |
| Ieșiri folosite | `sensor` (diagnostic) | `MOSFET` / `digitală` / `ambele` |
| Restart | `button` (configurare) | |

Fiecare lumină are atributele `output` (`MOS` / `PIX`) și `inputs`. Dispozitivele șterse (de exemplu când dezactivezi o ieșire) dispar automat din HA.

## Topicuri

Prefixul implicit e `ledcontroller` (din tabul MQTT). La mai multe plăci, dă fiecăreia alt prefix.

| Topic | Direcție | Conținut |
|---|---|---|
| `ledcontroller/status` | placă → | `online` / `offline` (retained, last will) |
| `ledcontroller/<id>/state` | placă → | stare JSON (retained), vezi mai jos |
| `ledcontroller/<id>/set` | → placă | comenzi |
| `ledcontroller/<id>/attr` | placă → | `{"output":"PIX","inputs":["IN1","IN2"]}` |
| `ledcontroller/diag` | placă → | `{"ip":"…","up":93784,"rssi":-58,"outputs":"ambele","heap":171240}`, la fiecare minut |
| `ledcontroller/cmd` | → placă | `restart` |

Stare, banda clasică: `{"state":"ON","color_mode":"brightness","brightness":184}`

Stare, banda digitală: `{"state":"ON","color_mode":"rgb","brightness":204,"color":{"r":255,"g":120,"b":0}}` (la RGBW și `"w"`). La banda alb cald + rece: `{"state":"ON","color_mode":"color_temp","brightness":204,"color_temp":300}` (mired = 1 000 000 / K; 300 ≈ 3330 K).

### Comenzi pe `ledcontroller/<id>/set`

| Mesaj | Efect |
|---|---|
| `{"state":"ON"}` | Aprinde la ultima luminozitate și culoare |
| `{"state":"ON","brightness":128}` | Aprinde la ~50% |
| `{"state":"ON","color":{"r":255,"g":0,"b":0}}` | Banda digitală pe roșu |
| `{"color":{"r":0,"g":0,"b":255,"w":80}}` | Culoare + alb (SK6812), aprinde |
| `{"state":"ON","color_temp":370}` | Banda alb cald + rece pe cald (370 mired ≈ 2700 K) |
| `{"effect":"Secvențial de la început"}` | Schimbă efectul de aprindere/stingere (banda digitală); se salvează pe placă |
| `{"state":"OFF"}` | Stinge (luminozitatea și culoarea se țin minte) |
| `ON` / `OFF` / `TOGGLE` | Text simplu |

```bash
mosquitto_pub -h 192.168.0.197 -u mqtt -P parola -t ledcontroller/led_digital/set \
  -m '{"state":"ON","brightness":200,"color":{"r":255,"g":80,"b":0}}'
```

## Efectul secvențial din Home Assistant

Banda digitală are în HA câmpul **Efect**: *Fără efect*, *Secvențial de la început*, *Secvențial de la capăt*, *Secvențial din mijloc*, *Secvențial de la margini*. E același efect ca în editorul din interfața web. O alegere făcută din HA se **salvează în configurația plăcii** (rămâne după restart sau pană de curent), iar interfața web deschisă se actualizează singură. Cu lumina aprinsă, efectul nou se vede la următoarea stingere/aprindere; alegerea unui efect cu lumina stinsă o aprinde direct cu efectul ales. Durata efectului se setează din interfața web.

## Când HA repornește

Placa ascultă `homeassistant/status` și retrimite discovery + stările când HA anunță `online`.

## Trecerea de la ESPHome

Configurația veche `yaml code/led-control.yaml` (ESPHome, `neopixelbus` WS2811 GRB pe GPIO4) corespunde aici cu: ieșire **Digitală**, cip **WS2811**, ordine **GRB**. Entitățile din HA sunt noi (vin prin MQTT, nu prin API-ul ESPHome), deci după trecere șterge device-ul vechi din integrarea ESPHome și actualizează automatizările cu noile entități `light`.
