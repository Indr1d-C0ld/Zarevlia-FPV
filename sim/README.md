# Melchior Flight Model (MFM) — nucleo di volo e radio

Libreria C++20 **indipendente da Unreal** che simula il multirotore a 1 kHz. Specifica: [`design/03_modello_di_volo.md`](../design/03_modello_di_volo.md).

## Compilare, testare, banco prova

```bash
cmake -S sim -B sim/build -G Ninja
```
```bash
cmake --build sim/build
```
```bash
sim/build/mfm_tests
```
```bash
sim/build/mfm_bench sim/build
```
```bash
sim/build/mfm_radio
```

- `mfm_tests [filtro]`: test automatici (modelli singoli e voli a circuito chiuso). Nessuna dipendenza esterna.
- `mfm_radio`: tabella delle portate in campo aperto per comando (per famiglia, frequenza di pacchetti, potenza e quota) e video (analogico e digitale per potenza).
- `mfm_bench [cartella]`: caratterizza i preset (massa, inerzie, spinta/peso, gas e corrente di hovering, autonomia, salita) e registra un volo dimostrativo in `blackbox_vespra7.csv` (500 Hz).

## Convenzioni

| Cosa | Convenzione |
|---|---|
| Unità | SI ovunque (m, kg, s, N, rad); `_deg`, `_dps` dove indicato |
| Corpo | FLU destrorso: x avanti, y sinistra, z su |
| Mondo | z verso l'alto, gravità −z. La conversione verso Unreal (sinistrorso, cm) la fa lo strato di integrazione |
| Rotazioni positive | rollio +x = rollio a destra; beccheggio +y = muso giù; imbardata +z = muso a sinistra |
| Stick | destra, avanti, destra = positivi; gas 0..1 |
| Motori quad X | 0 ant. destro (antiorario), 1 ant. sinistro (orario), 2 post. destro (orario), 3 post. sinistro (antiorario) |

## Stato (fasi 1–6 completate)

| Modulo | File | Contenuto |
|---|---|---|
| Matematica | `math.hpp` | vettori, matrici, quaternioni, interpolazione, filtro passa basso |
| Corpo rigido | `rigid_body.*` | massa, baricentro e tensore d'inerzia dai componenti; rotazione integrata sul momento angolare con schema al punto medio (stabile anche rotolando a migliaia di °/s) |
| Propulsione | `powertrain.hpp`, `motor.cpp`, `propeller.cpp`, `battery.cpp` | motore brushless (Kv, R, I₀, inerzia, limite di corrente) con resistenza e magnete dipendenti dalla temperatura; elica con C_T/C_P dipendenti dall'avanzamento; batteria a circuito equivalente (R₀ + RC) con curva di tensione per chimica, resistenza di Arrhenius, capacità ridotta dal freddo, termica con isolamento e flusso d'aria, usura fra i voli e danno termico; tensione del bus risolta in modo implicito |
| Aerodinamica | `aero.*`, `rotor.cpp`, `wind.*` | densità dell'aria, resistenza per asse, forza H dei rotori, effetto suolo. Rotore con velocità indotta (teoria dell'impulso di Glauert; curva empirica in discesa assiale; mulinello): portanza traslazionale e potenza indotta variabile. Anello vorticoso con perdita di spinta e fluttuazioni indipendenti per rotore (propwash). Campo di vento: profilo logaritmico con rugosità, turbolenza di Dryden, raffiche 1 − coseno, zone di scia dietro ostacoli |
| Controllo | `control.hpp`, `rates.cpp`, `pid.cpp`, `mixer.cpp`, `flight_controller.cpp` | rates Betaflight e Actual, PID in scala Betaflight con feedforward, D sulla misura filtrato, I-term relax, TPA, filtro RPM (notch per motore e armonica dalla telemetria degli ESC) e passa basso del giroscopio, mixer con airmode e desaturazione, curva del gas, armamento a gas basso e in piano. Modalità ACRO, ANGOLO, ORIZZONTE, QUOTA (con apprendimento del gas di hovering), POSIZIONE (con ripiego su QUOTA senza GPS). Failsafe a due stadi: caduta, atterraggio, rientro automatico con GPS. Tartaruga. Limitatore della corrente del pacco. Gas del gamepad con frizione (centro = hovering) |
| Termica | `thermal.hpp` | nodo termico per dispositivo (capacità, conduttanza crescente con il flusso d'aria, avvisi e guasti): motori, ESC, VTX con riduzione automatica di potenza |
| Sensori | `sensors.*` | IMU con rumore, deriva residua, saturazione e vibrazioni dei rotori proporzionali allo sbilanciamento delle eliche; barometro con errore da velocità dell'aria e scia vicino al suolo; GPS a 10 Hz con latenza, errore correlato, disturbo (perdita del fix e riacquisizione) e falsificazione; bussola disturbata dalla corrente e da anomalie magnetiche. Modalità ideale per isolare fisica e controllo |
| Stima | `estimator.*` | assetto con filtro di Mahony (correzione sospesa se ‖a‖ ≠ g, compensazione orizzontale con l'accelerazione dal GPS); quota con osservatore barometrico e stima della deriva dell'accelerometro; posizione con GPS compensato per la latenza |
| Radio (R1) | `radio.*` | antenne con diagramma, orientamento e polarizzazione; ombra del telaio; perdite su suolo piatto (spazio libero, due raggi, orizzonte radio); rumore e SINR; collegamento di comando con pacchetti, qualità (LQ) e failsafe; qualità del video analogico (graduale) e digitale (a scogliera); stazione di terra con diversità; preset Arcspire e Ondalink. Specifica: [`design/04_radio_e_guerra_elettronica.md`](../design/04_radio_e_guerra_elettronica.md) |
| Radio (R2) | `radio_path.*` | profilo del percorso (terreno, chiome, tetti) con curvatura terrestre 4/3; diffrazione a spigoli ITU-R P.526 con metodo di Deygout (spigoli secondari solo se tagliano la linea); vegetazione di Weissberger con stagione; pareti per materiale e frequenza, con pareti interne; il segnale sceglie fra attraversare e scavalcare; il suolo liscio della fase R1 resta il riferimento e gli ostacoli contano come eccesso; `PathLossProvider` per collegare il mondo di gioco a `RadioSystem`; mondo sintetico per i test |
| Guerra elettronica (R3) | `ew.*` | mondo radio con disturbatori continui, a spot, a scansione e reattivi (ciclo di lavoro, autonomia, potenza regolata dalla difficoltà), linee elettriche, altri emettitori; canali del salto di frequenza (ogni pacchetto sul suo canale) e doppia banda Ondalink Dual; diversità video scelta sul SINR; disturbo e falsificazione del GPS verso i sensori (`GnssEw::applyTo`); analizzatore di spettro Orvel e goniometria con incrocio dei rilevamenti; goniometri nemici Pelk-DF che localizzano le nostre emissioni; catalogo Sordak/Skell (Unione) e Vessk/Dravo/Ostrel/Lunev (Kestria); livelli Recluta, Veterano, Realistico |
| Ripetitori (R4) | `relay.*` | catena stazione → ripetitore → drone per comando e video: qualità come prodotto delle tratte, latenza come somma più l'elaborazione di bordo; la seconda tratta del comando a 915 MHz, il video verso la stazione digitale a 3,3 GHz; due tratte analogiche sommano i rumori, con una digitale restano i difetti peggiori; ripetitore spento, scarico o abbattuto = catena persa; ripetitori Torvi-R (a terra, a batteria) e Celvo-A (aerostato); drone madre Albatra-M ad ala fissa con guida verso un punto o in orbita, potenza con resistenza di forma e indotta (peso, virata, salita), vani di carico, rilascio degli FPV con stato iniziale per `Drone::resetInFlight` |
| Fibra ottica (R5) | `fiber.*` | bobina sul drone (Lumafil 10/15/20 km) con massa che cala, posa del cavo a terra o sopra gli ostacoli, tratto sospeso a catenaria che pesa sul drone e prende vento (`Environment::externalForceWorld`, `Drone::setSpoolMass`); tensione di svolgimento con attrito, velocità, accelerazione e adesione delle spire; rotture per tensione, fine bobina, groviglio, impigliamento, eliche, veicoli e tagli, con la causa per le statistiche; comando e video senza disturbi né emissioni; riflessi del sole sul cavo e risalita del cavo fino alla stazione; preset `vespraF` |
| Danni | `damage.*` | stato persistente dei danni per componente (eliche scheggiate o spezzate, bracci piegati o rotti, usura dei motori, telecamera, antenne VTX e ricevitore, crepe del telaio, distruzione); soglie d'impatto; riparazione; eventi di danno per statistiche e achievements |
| Drone | `drone.*` | assemblaggio, passo di simulazione, reazione delle coppie, effetto giroscopico, motori reversibili, contatto col suolo a più punti legati ai componenti (molla, smorzamento, attrito, urti che danneggiano la parte colpita), colpi d'elica dal disco contro il suolo, spinta ridotta o deviata dai danni, sensori con disponibilità di GPS e barometro, brownout del controllore, avvio in volo con motori in rotazione, telemetria |
| Ostacoli | `obstacles.*` | primitive analitiche (scatola orientata, cilindro, cono tronco) con distanza con segno e normale; rigide (muri, tronchi, ponti) o fogliame (chiome). Il drone le usa con lo stesso contatto a punti del suolo, lungo la normale dell'ostacolo più penetrato, con urti che danneggiano la parte colpita; colpi d'elica quando il disco entra in un ostacolo; nel fogliame una resistenza quadratica che cresce con la profondità e rametti che scheggiano le eliche. Chi chiama passa gli ostacoli vicini in `Environment::obstacles` |
| Preset | `presets.*` | Vespra-7 con componenti di fantasia (Halvo, Ferrolume, Celdra) |
| Strumenti | `blackbox.*`, `virtual_pilot.hpp`, `tools/bench.cpp` | registro di volo CSV, pilota virtuale per test, banco prova |

Risultati attuali (Vespra-7 con 0,6 kg di carico, 15 °C):
- massa 2,11 kg; gas di hovering 36%; 18,7 A in hovering; circa 22 minuti di hovering;
- gradino di rollio: 50% in 32 ms, picco +10%;
- flip in 0,54 s con recupero in piano;
- ANGOLO: stick al 50% = 30° esatti; QUOTA: ±0,02 m, salita 5,05 m/s, hovering appreso 0,369 (vero 0,364);
- POSIZIONE con vento di 5 m/s: 2 cm di scostamento in 20 s; senza GPS ripiega su QUOTA e deriva;
- failsafe: atterraggio da 20 m in 15,5 s; rientro automatico da 134 m in 59 s con atterraggio a casa;
- tartaruga: da capovolto a dritto in meno di mezzo secondo;
- a giri costanti, in volo traslato a 10 m/s: +8,5% di spinta con il 7% di coppia in meno;
- propwash: in discesa verticale a 7 m/s oscillazioni di 25°/s (valore efficace), nulle alla stessa discesa in avanzamento;
- POSIZIONE con vento di 8 m/s, turbolenza e raffiche: scostamento massimo 2,5 m;
- batteria: R₀ ×3,5 a −15 °C; dopo 30 s di hovering la cella fredda sta 0,27 V sotto quella a 20 °C; il pacco si scalda da solo in volo; salita a gas pieno a −15 °C 14,8 m/s contro 22,4;
- dopo 2 minuti di hovering: motore 52 °C, ESC 36 °C; il VTX da 1 W a terra supera 85 °C e riduce la potenza, in volo resta a 50 °C;
- brownout: a −25 °C con pacco usurato e gas spalancato da terra il controllore si riavvia; con limitatore e gas progressivo il decollo riesce;
- filtro RPM con eliche sbilanciate: rumore sui motori ridotto di ~7 volte, motore 7 °C più freddo dopo un minuto;
- ANGOLO al 50% di stick per 3 s: 31° con GPS, 36° senza (deriva dell'orizzonte da accelerazione laterale);
- POSIZIONE per 60 s con GPS reale: scostamento massimo 1,9 m; disturbo GPS: fix perso in ~3 s, ripreso ~10 s dopo;
- falsificazione GPS a 1 m/s per 20 s: il drone si sposta di 20 m credendo di essere fermo;
- danni: caduta da 1,5 m piega i bracci di ~4,5° ma si vola ancora; elica scheggiata al 50% triplica le vibrazioni; un'elica spezzata fa perdere il controllo del quadricottero; picchiata a 17 m/s distrugge il drone; cuscinetti consumati scaldano il motore di ~23 °C in più.

- radio: comando a 868 MHz e 100 mW con drone a 50 m oltre 35 km in campo aperto; video analogico a 600 mW pulito fino a ~1 km e perso a ~11 km, digitale perfetto fino a ~5 km e perso a ~8,5 km; fuori portata il failsafe riporta a terra il drone.
- radio R2: una collina di 60 m a metà di 3 km costa +35 dB a 868 MHz e +55 dB a 5,8 GHz, e a 250 m di quota il costo sparisce; un bosco di 150 m costa +25 dB a 868 MHz e +43 dB a 5,8 GHz d'estate (+26 dB d'inverno); un edificio in cemento armato +54 dB a 5,8 GHz, in vetro +16 dB; dietro una collina a 1,8 km il comando a 868 MHz resta al 100% mentre il video a 5,8 GHz si perde, e salendo a 150 m torna.
- guerra elettronica R3: un Vessk-T (10 W per banda) sul bersaglio toglie il comando a ~540 m con 100 mW e a ~220 m con 1 W; uno spot di 2 MHz lascia LQ al 92% grazie al salto di frequenza; la doppia banda tiene se il disturbo copre solo 868 MHz; un disturbatore a scansione porta LQ al 70–80% senza far scattare il failsafe; il reattivo Dravo-R si accende quando il drone si avvicina; il Sordak-G toglie il GPS entro ~1 km; due goniometri a 5 km individuano la stazione in ~5,5 min con 1 W e ~24 min con 100 mW.
- ripetitori R4: un Torvi-R sulla cima di una collina riporta il video a un drone basso nascosto dietro di essa, con ~33 ms di comando invece di 15; un Albatra-M a 300 m porta comando e video a un FPV a 25,8 km e 30 m di quota, dove il video diretto è perso; l'Albatra-M vola ~3,3 h vuoto e ~2,5 h con due Vespra-7; l'FPV rilasciato a 22 m/s si stabilizza in AltHold perdendo ~1 m; i goniometri nemici individuano un ripetitore a terra in ~2,5 min, non l'Albatra-M in orbita.
- fibra ottica R5: a 20 m/s e 30 m il cavo tocca terra ~150 m dietro il drone con meno di 1 N di tensione; su 9,5 km si spezza nel 10% dei voli a 90 km/h e nel 70% a 144 km/h; tornare indietro lungo il proprio cavo lo taglia con le eliche, virare di lato no; sorvolando un filare il cavo si posa sulle chiome e si spezza circa una volta su dieci; un Vespra-F in AltHold con vento laterale di 6 m/s srotola 700 m in 40 s senza perdere quota.

- ostacoli: a 10 m/s contro un muro il drone si ferma davanti alla faccia (urto, 16 eventi di danno, distrutto); fermo a 60 cm da un tronco nessun contatto; entrando in una chioma a 10 m/s scende a meno di 1 m/s e le eliche si spezzano sui rami.

116 test superati in meno di un minuto (alcuni simulano voli completi), con sensori realistici anche nelle prove delle fasi precedenti.

### Prossime fasi
1. **Radio R6**: integrazione Unreal (tracciamenti per il profilo, effetti video, HUD).
2. **HUD e stazione di terra** (documento di progetto da scrivere): OSD FPV realistico, navigazione e comando, telemetria.
3. **Integrazione Unreal**: plugin che incapsula il nucleo, collisioni con il mondo al posto del piano, comandi via SDL3.
