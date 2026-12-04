# Modelli procedurali (fase W2 del mondo sandbox)

Alberi ed edifici di Zarevlia generati con script, senza modelli di terzi: originali e riproducibili. Gli script scrivono
file glTF binari (`.glb`) in `/media/randolph/Data/Melchior-dati/modelli`, fuori dal repository; in Unreal si importano
come mesh statiche con Nanite (`tools/ue/import_models.py`) e gli asset importati stanno in `game/Melchior/Content/Modelli`.

| Script | Contenuto |
|---|---|
| `mesh.py` | libreria: scatole, prismi, cilindri, coni, ellissoidi deformati, una sezione per materiale (in Unreal uno slot), normali piatte o morbide, UV planari in metri; scrittura glTF (`x, z, −y`) |
| `trees.py` | le sette specie della foresta-steppa dell'Europa orientale (quercia farnia, frassino maggiore, pino silvestre, betulla, salice bianco, pioppo nero, robinia), tre varianti ciascuna, alte 1 m (in gioco si scalano all'altezza dell'albero) |
| `buildings.py` | case rurali (a due falde, a padiglione, con annesso), stalla, condominio prefabbricato di 5 e 9 piani, capannone, hangar ad arco, chiesa con cupola a cipolla, campanile, silos, ciminiera; stati intatto, danneggiato e crollato (solo aspetto) |
| `vehicles.py` | mezzi, apparati e persone della zona vicina (fase W5): vedi [Mezzi, apparati e persone](#mezzi-apparati-e-persone-fase-w5) |
| `aircraft.py` | velivoli nostri (`<dati>/modelli/velivoli`, si importano in `/Game/Modelli/Velivoli` con `MEL_NANITE=0`): il drone madre Albatra-M; il quadricottero Vespra-7 senza eliche; `elica_7`, tripala da 7 pollici che in gioco gira con i giri del simulatore; `disco_elica`, disco semitrasparente che la sostituisce sopra i 2000 giri. Origine nel baricentro (eliche: nel mozzo), muso verso +x. L'obiettivo del Vespra-7 sta quasi 2 cm sopra il piano delle eliche: così le estremità dei dischi anteriori entrano negli angoli bassi dell'immagine |
| `parts.py` | parti dei mezzi e degli apparati per il calcolo del colpo (design/13) e profilo a spigoli vivi di ogni modello per il riquadro a raggi X; scrive `game/Melchior/Content/Modelli/parti_mezzi.json` e i pezzi per parte in `<dati>/modelli/mezzi_parti` (si importano in `/Game/Modelli/MezziParti` con `MEL_NANITE=0`). Valori di gioco, inventati. La texture delle particelle è in `tools/fx/textures.py` e si importa con `tools/ue/import_fx.py` |
| `building_parts.py` | parti degli edifici e loro pezzi: scrive `parti_edifici.json` e i pezzi per parte in `<dati>/modelli/edifici_parti` (si importano in `/Game/Modelli/EdificiParti` con `MEL_NANITE=0`) |
| `building_parts.py` | parti degli edifici (muri, tetto, solai, parte portante) e loro profilo; scrive `parti_edifici.json`. Valori di gioco, inventati |
| `preview.py` | anteprima dei `.glb` senza motore (rasterizzazione con z-buffer) |

```bash
python3 -I tools/models/trees.py
python3 -I tools/models/buildings.py
source tools/ue/ue_env.sh
"${UE_ENV[@]}" "$UE_EDITOR_CMD" "$PWD/game/Melchior/Melchior.uproject" -run=pythonscript \
  -script="$PWD/tools/ue/import_models.py /media/randolph/Data/Melchior-dati/modelli/alberi /Game/Modelli/Alberi" -unattended -nullrhi
# stesso comando con .../modelli/edifici e /Game/Modelli/Edifici; MEL_RIFAI_MATERIALI=1 ricrea i materiali
```

## Alberi per habitat

Come nella foresta-steppa dell'Europa orientale (47–50° N, clima continentale), la specie dipende dal luogo (`export_tile.py`):

| Habitat | Regola | Specie |
|---|---|---|
| Rive e golene | entro 150 m dall'acqua e meno di 8 m sopra il fiume | salice bianco e pioppo nero, metà e metà |
| Terrazzi sabbiosi della valle | meno di 25 m sopra il fiume | pino silvestre (75%) con betulla |
| Altopiano e forre | il resto dei boschi | querceto di farnia (65%) con frassino |
| Filari frangivento | — | robinia (70%) con frassino |

Altezze di 11–22 m moltiplicate per specie: pioppo ×1,3, pino ×1,1, frassino ×1,05, quercia e robinia ×1, betulla ×0,85, salice ×0,65.

## Convenzioni

- **Dimensioni nominali**: asse lungo lungo x, base a z = 0, centrati in x e y. In gioco ogni edificio di `villages.py` sceglie il modello per tipo, forma (stabile per edificio) e stato e lo scala alle sue misure (`dimensioni.json`); gli alberi si scalano in modo uniforme all'altezza.
- **Materiali per nome**: il nome del materiale nel glTF diventa lo slot; l'importatore assegna i materiali di Melchior (`/Game/Modelli/Materiali/M_<nome>`). Colori per istanza (`PerInstanceRandom`): fra due toni per foglie, aghi e corteccia; da una tavolozza per i muri delle case (bianco, ocra, azzurro, verde chiaro, mattone, crema) e per i tetti (grigio, rosso, verde, grigio chiaro, marrone).
- **Collisioni**: ogni modello ha le sue forme semplici in `collisioni.json` (scatole, cilindri, coni; rigide o di fogliame, in metri del modello). L'importatore le copia in `Content/Modelli/collisioni_<cartella>.json`, che `FMelObstacleGather` legge in gioco: alberi con tronco rigido e chioma di fogliame, edifici con il corpo e il tetto come scatole. Per il gioco impacchettato questi file andranno aggiunti alle cartelle da includere.
- **Edifici con Nanite**, in componenti istanziati semplici (l'albero di culling dei gerarchici non serve a Nanite).
- **Alberi senza Nanite** (`MEL_NANITE=0` all'importazione), in componenti gerarchici con distanza di disegno di 3,5 km e tre livelli di dettaglio scritti da `trees.py` (`_LOD1`: chioma di tre nuvole; `_LOD2`: una nuvola), passaggi a 10% e 3% dello schermo. La riduzione automatica di Unreal non è disponibile negli script senza finestra; i LOD si copiano con `UMelTerrainLibrary::SetLodsFromMeshes`, che carica il modulo dell'editor delle mesh.
- **Una variante per specie e per cella di 2 km**: così ogni cella ha al più 7 insiemi di istanze d'albero invece di 21; la varietà fra alberi vicini viene da colore e scala orizzontale per istanza.

## Mezzi, apparati e persone (fase W5)

`python3 -I tools/models/vehicles.py` scrive in `/media/randolph/Data/Melchior-dati/modelli/mezzi` un `.glb` per modello, i `_LOD1`, `dimensioni.json` (ingombro reale, triangoli, materiali), `collisioni.json` e le anteprime (`anteprima_<nome>.png`, i fogli alla stessa scala `anteprima_mezzi.png` e `anteprima_mezzi_lod1.png`; `--senza-anteprime` le salta). Lo script controlla da sé materiali, base a terra, misure entro il 10%, fari sul muso e triangoli dei LOD, ed esce con errore se qualcosa non torna. Nessun mezzo reale riconoscibile. Fino al 2026-12-03 c'erano solo trasporto e apparati radio ([`design/10`](../../design/10_zona_vicina.md) §2); dal 2026-12-04, su richiesta dell'utente, anche i mezzi da combattimento e le posizioni di fantasia di [`design/15`](../../design/15_mezzi_da_combattimento.md).

| Modello | Contenuto |
|---|---|
| `autocarro`, `autocisterna` | autocarro a tre assi, 7,5 × 2,5 × 3,2 m: cassone col telone, o cisterna cilindrica sullo stesso telaio |
| `auto`, `furgone`, `autobus` | berlina compatta (4,3 × 1,7 × 1,45 m), furgone chiuso (5 × 2 × 2,3 m), autobus extraurbano (11 × 2,5 × 3,1 m) |
| `trattore`, `rimorchio` | trattore con cabina (4,2 × 2,1 × 2,75 m) e rimorchio agricolo a due assi (5 × 2,3 × 1,8 m, timone verso +x: l'occhione è a x = +2,5 m, il gancio del trattore a x = −1,9 m) |
| `fuoristrada` | fuoristrada a cinque porte degli osservatori (4,7 × 2 × 2 m con ruota di scorta e antenna), riquadri `Sigla` sulle portiere e sul tetto |
| `mezzo_antenna` | autocarro leggero (6 × 2,3 m) con traliccio telescopico fino a 6 m, antenne a 6,3 m: il disturbatore su mezzo |
| `disturbatore` | cassa su treppiede con tre fruste e un pannello direttivo verso +x (2,5 m), col telo mimetico accanto (verso +y) |
| `goniometro` | palo strallato di 8 m con otto dipoli in cerchio e la cassa alla base; stralli fino a 3,4 m dal palo |
| `postazione_droni` | telo mimetico su quattro pali (4 × 3 × 2 m, lato alto verso +x), casse, tavolo col comando, antenna su treppiede |
| `persona_ferma`, `persona_cammina_a`, `persona_cammina_b` | figura di 1,75 m rivolta verso +x; le due pose del passo sono speculari (stessi materiali e proporzioni), da alternare |

- **Orientamento**: muso verso +x, ruote a z = 0. Mezzi, disturbatore e postazione sono centrati in x e y sull'ingombro; goniometro e persone hanno l'origine sul proprio asse (il palo, il corpo).
- **LOD**: ogni mezzo ha `<nome>_LOD1.glb`, di sole scatole (30–72 triangoli) e con gli stessi materiali del modello pieno; apparati e persone no. L'importatore li usa con `MEL_NANITE=0`, come per gli alberi.
- **Collisioni**: una o due scatole per mezzo (corpo e cabina), in più un cilindro per il traliccio; un cilindro per il palo del goniometro e una scatola per la sua cassa; una scatola per disturbatore e postazione; nessuna per le persone e per gli stralli.
- **Materiali**: `Carrozzeria`, `Telone`, `Vetro`, `Gomma`, `Metallo_scuro`, `Metallo_chiaro`, `Fari`, `Sigla`, `Mimetico`, `Pelle`, `Abito_sopra`, `Abito_sotto`, `Scarpe`. `Sigla` è solo un riquadro piatto (blu scuro provvisorio), senza testo.
- **Colore per istanza**: lo prendono `Carrozzeria` (cabine, cassoni, cisterna, cofano e parafanghi), `Abito_sopra` e `Abito_sotto`. L'importatore dà loro una tavolozza a caso (`PerInstanceRandom`: quella civile per la carrozzeria), che va bene per auto e persone; per le fazioni il colore va scelto dal gioco per istanza. Tavolozze proposte (colori lineari):

| Chi | `Carrozzeria` |
|---|---|
| Unione Varkandese | grafite (0,05 0,05 0,055), grigio-verde scuro (0,07 0,09 0,07) |
| Repubblica di Kestria | ocra (0,45 0,30 0,10), verde salvia (0,30 0,36 0,27) |
| Osservatori MOI | bianco (0,80 0,80 0,78) |
| Civili | bianco (0,70 0,70 0,68), argento (0,42 0,43 0,45), blu (0,03 0,08 0,22), rosso scuro (0,22 0,02 0,02), verde (0,04 0,12 0,06), beige (0,50 0,42 0,28) |
| Trattori | rosso (0,35 0,03 0,02), blu (0,03 0,10 0,30), verde (0,04 0,20 0,06) |
| Autobus | giallo (0,65 0,42 0,04), bianco |

Abiti: sopra blu, rosso scuro, grigio scuro, beige, verde, chiaro; sotto blu scuro, nero, marrone, grigio (valori in `tools/ue/import_models.py`).

## Prestazioni

Mappa intera, RTX 3060, 1080p, macchina libera: **77–79 fotogrammi/s** nel caso peggiore (fermo verso l'orizzonte, al centro e sopra Kostenhorod) e **94–107** in volo.

Attenzione nelle misure: il collo di bottiglia è il thread di rendering sulla CPU, quindi altri processi pesanti falsano tutto. Il 2026-11-27 un emulatore Android e un Chromium senza finestra occupavano ~20 dei 24 thread e le misure erano scese a 42–46 con qualunque combinazione di modelli. Prima di misurare controllare il carico (`uptime`). Le variabili `MEL_ALBERI_SEMPLICI=1` e `MEL_EDIFICI_SEMPLICI=1` di `make_tile_map.py` rimettono le forme di base, per i confronti.
