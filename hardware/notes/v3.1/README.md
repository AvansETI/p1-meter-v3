# v3.1 ontwerpnotities: ideale diode tussen C1 en VBUS (2026-12-02)

Doel: USB-only start (inrush in C1 = 10 000 uF) oplossen zonder C1 te vergroten. C1 blijft 10 000 uF.
Alles hier is werkdocumentatie; er is nog geen schema/print aangepast.

## Probleem
C1 hangt op knooppunt B = VBUS. Bij inpluggen van USB laadt C1 direct uit de USB-host (spec: max ~10 uF bij hot-plug)
-> host begrenst / spanning zakt -> ESP start niet. C1 is alleen nodig in meter-modus (Q1 begrenst daar op 158-227 mA).

## Voorgestelde oplossing
Ideale diode tussen C1 (anode, IN/VDD) en VBUS (kathode, OUT): sluit USB -> C1 uit, C1 -> ESP geleidt.
Netlist: net BC = {Q1 pin2, C1+, U3 VDD, U3 EN}; net VBUS = {U1 pin1, D2 pin2 (anode), U3 OUT}.
D2 blijft (VBUS -> A, Data Request bij DSMR <= 4). In USB-modus laadt C1 via D2 -> A -> Q1 (begrensd, <= ~0,2 A).

## Simulatie (scripts in sim/, uitbreiding van ../../scripts/sim.py; model ESP-profiel/limiter ongewijzigd)
- Gewone Schottky 1N5817 als diode: typisch OK, slechtste hoek 6 resets (opstart WiFi): afgevallen.
- Passieve P-MOSFET-soft-start (RC/Miller): USB-piek 1,9-4,4 A, of gate-tijdconstante ~1 s en dan resets: afgevallen.
- Ideale diode, C1 = 10 000 uF, slechtste hoek (meter): zie tabel.

| Ron-equivalent | normaal | zonder stroombesparing | stress zonder 802.11b |
|---|---|---|---|
| 0,085 ohm (WLP) | 0 resets, 3,30 V | 0 resets, 3,02 V | 0 resets, 3,07 V |
| 0,2 ohm (SOT-23-5 typ) | 0 resets, 3,30 V | 1 reset, 3,00 V | 0 resets, 3,03 V |
| 0,35 ohm (SOT-23-5 max) | 0 resets, 3,25 V | 1 reset, 3,00 V | 1 reset, 3,00 V |
Huidig ontwerp (geen diode): 0 resets overal, minimum 3,05 V (zonder stroombesparing).
USB-modus met ideale diode: ESP start na 0,15 s, USB-piek 0,39 A, C1 >= 4 V na 0,23-0,29 s.
Trip-drempel supervisor in model: 3,0 V (slechtste hoek).

## MAX40200 datasheet (Maxim, gelezen via kopie datasheet.chipsmall.com/MAX40200ANS/104102.pdf, 15 p.)
- Abs. max any pin: -0,3 .. +6 V; VDD 1,5-5,5 V; stabiele COUT 0,3-100 uF (min 0,33 uF op OUT en op VDD).
- Doorlaat (VDD-OUT) bij VDD = 3,3 V, typ / max:
  - WLP:  100 mA 21/52 mV; 200 mA 24/57; 500 mA 43/89; 1 A 85/175 mV.
  - SOT-23-5 (JLCPCB C2649430): 100 mA 32/65; 200 mA 46/90; 500 mA 97/175; 1 A 197/350 mV.
  Dus SOT-23-5 ~0,2 ohm (max ~0,35-0,45 ohm), WLP ~0,085 ohm. Alleen de WLP haalt de aangenomen 0,085 ohm.
- Sperren (EN laag of omgekeerd) tot 6 V; lekstroom omgekeerd 70 nA typ / 1,5 uA max; IDD 7 uA typ.
- Pinout SOT-23-5: 1 VDD, 2 GND, 3 EN, 4 NC, 5 OUT. EN actief hoog, naar VDD.
- Let op: datasheet adviseert CIN <= COUT/10 voor optimale transient (hier CIN = C1 10 mF >> COUT): op hardware toetsen.
- WLP is MAX40200ANS+T (LCSC C3227637, 0,73 x 0,73 mm); of JLCPCB dat kan plaatsen is niet nagegaan.

## JLCPCB
Economic PCBA 2-50 stuks, eenzijdig, SMD en THT; Standard 2-80 000, tweezijdig. THT-onderdelen met de hand gesoldeerd
(toeslag, bedrag niet geverifieerd). MAX40200AUK+T = Extended-onderdeel (toeslag per uniek onderdeel).

## Printplaat en doos (zie fitcheck.py)
Print 66,3 x 47,2 mm (X 97,536-163,83; Y 29,464-76,708), gaten H1 (129,8; 33,0), H2 (160,1; 72,9), H3 (101,2; 73,0),
RJ12 J1/J2 en LOLIN-positie komen uit rev 2.1. Print rust in de doos op z = 6,0 mm (6 mm ruimte eronder).
LOLIN op headers 13,5 mm hoog; C1 nu 41 mm hoog staand (doos ~49 mm binnenin).
Liggende C1 (40 x 18 mm) onder de print past niet (6 mm ruimte); boven de print: hoogte ~18 mm -> doos ~27 mm.

## JLCPCB en de WLP-uitvoering (onderzocht 2026-12-02, bronnen: jlcpcb.com capabilities/pricing, lcsc.com; niet live geverifieerd)
- MAX40200 WLP: 0,73 x 0,73 mm, 4 bumps, **0,35 mm bump-pitch** (datasheet). JLCPCB: min. IC-pitch 0,4 mm Economic / 0,35 mm Standard;
  min. BGA-pitch 0,5 mm Economic / 0,35 mm Standard (bronnen spreken elkaar deels tegen). WLP dus alleen mogelijk op Standard PCBA,
  op de grens van hun capaciteit; geen mogelijkheid om met de hand na te solderen of te inspecteren.
- LCSC C3227637 (WLP, "BGA-4 0.7x0.7"): voorraad JLCPCB 886, LCSC 691-2502; prijs 1+ ca. $0,55-0,78.
- Kosten (indicatief): Economic setup ca. $8,18, Standard ca. $25,56 per zijde; stencil ca. $1,50; Extended-onderdeel $1,50-3 per uniek onderdeel;
  handsolderen THT ca. $3,50 per bestelling; SMT ca. $0,0016 per joint.
- Advies: niet WLP. Alternatieven op Economic: 2x MAX40200AUK (SOT-23-5, C2649430) parallel (~0,1 ohm; parallel gebruik niet in datasheet
  bevestigd, op hardware toetsen), of ideale-diodecontroller (bijv. LTC4412, SOT-23-6) + P-FET met lage Rds(on).

## Alternatief (voorstel Arno 2026-12-02): ESP voeden via de 3V3-pin, VBUS/5V-pin niet voor C1 gebruiken
Eigen low-dropout-regelaar (C1 -> LDO -> 3V3-pin); de LDO op de LOLIN (ME6211, ron-equivalent 1,3-1,6 ohm) wordt omzeild.
- USB-inrush verdwijnt topologisch: C1 hangt niet meer aan VBUS. De 5V-pin (VBUS) voedt alleen D2 -> A (Data Request, en laadt C1 via Q1, <= 0,2 A).
- Geen ideale-diode-IC nodig.
- Simulatie (sim/run_ldo.py, slechtste hoek, eigen LDO met dropout 0,10 / 0,17 V bij 0,35 A):
  4700 uF: normaal 0 resets; zonder stroombesparing 0 resets (VDD min 3,22 / 3,14 V); stress zonder 802.11b 0 resets (3,16 / 3,09 V).
  6800 en 10 000 uF: VDD blijft 3,30 V. 3300 uF: 2 resets zonder stroombesparing. Stress met 802.11b faalt (ook in het huidige ontwerp; firmware zet 802.11b uit).
- Te verifieren: schema LOLIN C3 Mini (3V3-pin gevoed van buiten: terugstroom door ME6211 naar VBUS, twee regelaars parallel bij USB),
  keuze LDO (dropout <= 0,15 V bij 0,4 A, piekstroom >= 0,5 A, SMD), C1-grootte.

## LOLIN C3 Mini v2.1.0 schema gelezen (https://wemos-docs.readthedocs.io/en/latest/_static/files/sch_c3_mini_v2.1.0.pdf, KiCad 6.0.7)
- USB-C VBUS gaat **rechtstreeks** (geen diode) naar het net VBUS: ME6211C33 VIN (+ C17 10 uF) en header J3 pin 8 (de "5V"-pin).
  -> bevestigt de USB-inrush: C1 aan de 5V-pin hangt direct aan de USB-host.
- ME6211C33: VIN = VBUS, CE = VIN (altijd aan), VOUT = +3V3 met C18 10 uF + C2 100 nF; +3V3 op header J2 pin 8. Geen terugstroombeveiliging getekend.
- ESP32-C3 + WS2812B (U3, op de LOLIN zelf) hangen aan +3V3. EN: R3 10k naar 3V3, C14 1 uF naar GND, SW1.
- Gevolgen voor eigen LDO op de 3V3-pin:
  - Zonder USB: VOUT (3,3 V) > VIN (0 V): de PMOS-body-diode van de ME6211 laadt VBUS tot ca. 2,7 V (alleen C17 en de eigen Iq als belasting);
    geen groot verlies verwacht, maar de stroom uit onze LDO in rust is niet gemeten -> meten op prototype.
    D2 (anode aan 5V-pin) wordt hierdoor niet geleidend (A staat op ca. 4,5 V uit de meter).
  - Met USB: twee regelaars op 3V3; de hoogste uitgang wint, de andere staat uit. Onschadelijk.
  - USB-modus: ESP start uit de ME6211 (max ca. 0,5 A), C1 laadt via D2 -> A -> Q1 (<= 0,2 A); USB-piek kort ca. 0,4-0,6 A.

## Concept v3.1 (voorstel, 2026-12-02): schema en onderdelenlijst
- `schematic-v3.1.png/svg` (gegenereerd met scripts/schematic.py, schemdraw): Q1 -> B (C1 + U3 IN); U3 (MCP1825S-3302E/AB, TO-220) -> 3V3-pin van U1
  (C2 1 uF); de 5V-pin (VBUS) van U1 gaat alleen naar D2 (anode), D2-kathode naar A. C1 hangt dus niet meer aan VBUS.
- `BOM-v3.1-draft.csv`: U3 en C2 toegevoegd, C1 6800-10 000 uF, D2-opmerking.
- Open punten: print (build.py/KiCad 7 niet beschikbaar in deze omgeving), C1-maat en plaats (liggend boven de print), doos,
  prototypemeting: stroom uit U3 zonder USB (terugvoeding door ME6211), overgang USB <-> meter, VDD tijdens WiFi-start.

## PCB v3.1 (2026-12-02)
Board `../../pcb/v3.1/smartmeter-v3.1.kicad_pcb` is generated by `scripts/build_v3_1.py` from the v3 board (see `pcb/v3.1/README.md`).
U3 (TO-220, thermal: about 0,6 W peak at 5 V in, no heat sink needed) sits bottom right next to C1's voltage path; C1 lies in the right half (BOM 6800 uF 16 x 25 mm; room reserved for 10 000 uF up to 18 x 35,5 mm); resistors and diodes lie flat, nothing sits under the LOLIN; the external RGB led is dropped (WS2812B on the LOLIN, IO7); the new box is still open. Gerbers in `gerbers/v3.1`. Images: `pcb-v3.1-top.png`, `pcb-v3.1-bottom.png`.
