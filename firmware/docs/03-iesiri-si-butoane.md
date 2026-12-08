# 03 – Ieșiri și butoane

[← Prima pornire](02-prima-pornire.md) · [README](../README.md) · [Următorul: Home Assistant și MQTT →](04-home-assistant-mqtt.md)

![Tabul Dispozitive](img/02-dispozitive.png)

## Ieșiri folosite

| Selecție | Hardware | În firmware |
|---|---|---|
| **MOSFET** | Banda clasică între `VCC` (J2/J3) și `DIM-` (J4). PWM pe GPIO5. | Pinul de date (GPIO4) stă pe 0. |
| **Digitală** | Banda adresabilă: `VCC` + `DATA` pe J3, GND comun. Date pe GPIO4. | MOSFET-ul e oprit (gate pe 0). |
| **Ambele** | Amândouă legate în același timp. | Două lumini separate, fiecare cu setările ei. |

Când schimbi selecția:

- dispozitivul de pe ieșirea dezactivată e șters (cu confirmare);
- pentru ieșirea nou activată se adaugă singur un dispozitiv implicit, pe IN1 ▲ / IN2 ▼;
- apeși **Salvează pe placă** în bara de jos. Ieșirile se reconfigurează imediat, fără repornire.

În Home Assistant entitatea ieșirii dezactivate dispare automat.

## Banda digitală

| Setare | Ce pui |
|---|---|
| **Pixeli (adrese / cipuri)** | Câte cipuri are banda (câte adrese), nu câte LED-uri fizice. La benzile COB cu sute de LED-uri pe metru un cip comandă o grupă întreagă (de exemplu 13 pixeli pe 50 cm). Interval: 1 – 1000. 1 – 1000. La WS2811 pe 12 V un cip comandă de obicei 3 LED-uri (un segment tăiabil), deci 5 m × 60 LED/m = 100 de pixeli. Dacă pui mai mulți decât are banda, nu e nicio problemă; mai puțini înseamnă că restul benzii rămâne stinsă. |
| **Tip cip** | WS2811 (12/24 V, cel din configurația veche ESPHome), WS2812/WS2812B (5 V), WS2811 lent (400 kHz, benzi vechi), SK6812 RGBW (are și canal alb). |
| **Ordine culori** | Ordinea în care banda așteaptă culorile. Cele mai multe sunt GRB. Test: alege roșu din tabul Stare; dacă iese verde, schimbă GRB ↔ RGB; dacă iese albastru, încearcă BRG. |

**Tip LED-uri:** *Color (RGB / RGBW)* sau *Alb cald + rece (CCT)*. La benzile CCT (de obicei WS2811 cu un canal pentru LED-urile calde, unul pentru cele reci și unul liber), **Ordine canale** spune care canal e cald, care e rece și care e liber. Test: din tabul Stare pune temperatura pe „cald”; dacă se aprind LED-urile reci sau nimic, schimbă ordinea. **Temperatură LED cald / rece (K)** se iau de pe eticheta benzii (implicit 2700 K și 6500 K) și dau capetele sliderului și intervalul din Home Assistant. Între ele, LED-ul mai apropiat stă la maxim și celălalt se amestecă proporțional (la mijloc ambele sunt aprinse). Efectul secvențial, tranziția și butoanele merg la fel.

Fără segmente, toată banda primește aceeași culoare. Cu segmente (vezi mai jos), fiecare segment are culoarea lui. Culoarea se alege din tabul **Stare** (selector + culori rapide) sau din Home Assistant. La SK6812 apare și un slider **W** pentru canalul alb.

**Aprindere / stingere secvențială** (în editorul dispozitivului de bandă digitală): pixelii (segmentului) se aprind unul după altul, cu culoarea și luminozitatea setate, iar la stingere dispar în ordine inversă (ultimul aprins se stinge primul). Moduri: de la început spre capăt, de la capăt spre început, din mijloc spre margini, de la margini spre mijloc. **Durata** (implicit 700 ms) e pentru toată banda, sau pentru tot segmentul: pe 13 pixeli înseamnă ~55 ms/pixel. Efectul pornește la fel din butoane, din Home Assistant și din interfață; schimbările de luminozitate sau culoare cât banda e aprinsă folosesc tranziția obișnuită. Editorul are o previzualizare animată.

**Luminozitate maximă** (în editorul dispozitivului, implicit 80%) limitează curentul: 1 pixel WS2812 pe alb complet trage ~60 mA, deci 100 de pixeli = 6 A la 5 V. La 80% limitezi și încălzirea benzii și a sursei.

### Segmente

Banda digitală se poate împărți în **segmente**, fiecare o lumină separată: luminozitate, culoare sau temperatură de alb, tranziție, efect secvențial, butoane și o lumină proprie în Home Assistant. Cardul **Segmente bandă digitală** din tabul Dispozitive arată harta benzii, cu pixelul 1 la capătul legat la placă (DI).

- **+ Adaugă segment** deschide editorul cu primul interval liber. În editor setezi **De la pixelul / Până la pixelul**. Segmentele nu se pot suprapune; pixelii care nu aparțin niciunui segment rămân stinși.
- **Împarte banda în X părți** creează segmentele automat. Părțile dinspre capete sunt egale, cea din mijloc primește pixelii rămași (13 în 3 → 4 · 5 · 4; 40 în 7 → 5 · 5 · 5 · 10 · 5 · 5 · 5). La număr par de părți, restul se împarte între cele două din mijloc (31 în 4 → 7 · 9 · 8 · 7). Lumina existentă devine primul segment, cele noi îi copiază setările și butoanele. Dacă împarți în mai puține părți decât ai, cele în plus se șterg (cu confirmare); în 1 parte revii la o singură lumină pe toată banda.
- Maxim **30 de lumini** pe placă în total (segmentele plus banda clasică).
- Un segment se aprinde secvențial doar pe pixelii lui (de la capătul ales spre celălalt).

> Semnalul de date iese pe 3,3 V prin 470 Ω. Majoritatea benzilor WS2811 / WS2812B îl acceptă la distanțe mici. Dacă primul pixel pâlpâie sau culorile sunt aleatorii, scurtează firul de date până la bandă (sub ~1 m) și leagă GND-ul benzii direct la placă.

## Dispozitive și butoane

Ieșirea MOS are cel mult un dispozitiv; banda digitală are unul pe toată banda sau câte unul pe fiecare segment:

| Tip | Pe ieșirea | Ce face |
|---|---|---|
| **Dimmer** | MOS | Luminozitate 1–100%, gamma, ieșire minimă/maximă |
| **Comutator** | MOS | Doar on/off: buton cu revenire, întrerupător clasic sau „urmărește intrarea”; în HA ca lumină sau switch |
| **Bandă digitală** | PIX | Culoare + luminozitate, aceleași butoane ca dimmerul |

![Editorul de dispozitiv](img/03-editor-rgb.png)

Butoanele (dimmer și bandă digitală):

| Acțiune | Efect |
|---|---|
| Apăsare scurtă (sub 400 ms) pe oricare buton | Aprinde / stinge, la ultima luminozitate (și culoare) |
| Ține apăsat ▲ | Crește luminozitatea; din stins pornește de la minim |
| Ține apăsat ▼ | Scade luminozitatea, dar nu stinge |
| Un singur buton (lista „jos” goală) | Ținut apăsat alternează sus / jos |

**Ce comandă butoanele** (tabul Dispozitive): un tabel cu luminile pe rânduri și IN1 / IN2 pe coloane. Pentru fiecare lumină alegi ▲ sus, ▼ jos sau — (nimic). Dacă o lumină are doar ▲, butonul e „▲▼ buton unic”. Un buton poate comanda toate luminile, câteva sau niciuna; aceleași setări se văd și în editorul fiecărei lumini.

Când un buton comandă **mai multe lumini**, le comandă împreună:
- **apăsare scurtă:** dacă oricare e aprinsă, le stinge pe toate; altfel le aprinde pe toate (nu rămân unele aprinse și altele stinse);
- **apăsare lungă:** fiecare lumină pentru care butonul e ▲ crește, cele pentru care e ▼ scad; luminile cu buton unic merg toate în direcția hotărâtă de prima dintre ele.

**Implicit** IN1 și IN2 sunt puse pe toate ieșirile active, deci la „Ambele” un buton comandă ambele benzi deodată. Variante:

- **separat:** scoate IN2 de pe banda clasică și IN1 de pe cea digitală, apoi lasă lista „jos” goală. Fiecare bandă devine dimmer cu un singur buton (IN1 → MOS, IN2 → PIX);
- **doar una din butoane:** scoate butoanele de pe cealaltă ieșire; ea rămâne comandată doar din interfață și Home Assistant.

Setările de dimming (pas, interval, apăsare lungă, curbă gamma 2.0) sunt aceleași ca la LED Dimmer și House Master.

**Tranziție (ms)**, implicit 1000 ms ca în ESPHome: aprinderea, stingerea, schimbarea luminozității din HA sau din interfață și schimbarea culorii se fac lin, în timpul ăsta (pentru o schimbare de la 0 la 100%; o schimbare mai mică durează proporțional mai puțin). 0 = instant. Comutatoarele on/off nu au tranziție.

## Cablarea butoanelor (J1)

| J1 | Semnal |
|---|---|
| 1 | GND (comun) |
| 2 | IN2 – „jos” (GPIO7) |
| 3 | IN1 – „sus” (GPIO6) |

Butoane cu revenire între intrare și GND. Intrările au pull-up intern (~45 kΩ) și filtrare de 30 ms. La fire lungi folosește cablu torsadat, departe de 230 V.
