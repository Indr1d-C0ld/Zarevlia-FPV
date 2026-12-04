# Melchior — progetto Unreal Engine 5.6

Progetto C++ del gioco. Motore: Unreal Engine 5.6.1 installato con [`tools/ue`](../../tools/ue/README.md).

## Struttura

- **Un solo modulo di gioco** (`Source/Melchior`), che include anche le nostre librerie (`sim`, `stats`, `hud`, `input`) tramite collegamenti in `Private/Core` alle cartelle del repository: il codice resta uno solo. Su Linux Unreal compila ogni modulo come libreria separata con i simboli nascosti, e le librerie non hanno le macro di esportazione di Unreal.
- **Impostazioni del modulo**: eccezioni attive; nessuna intestazione precompilata, perché porterebbe le macro di Unreal (`check`, `verify`, `PI`…) nel nostro codice; niente compilazione per blocchi, perché ci sono funzioni ausiliarie omonime in file diversi.
- `AMelDronePawn`: il simulatore di volo a passi fissi di 1 ms (al massimo 100 per fotogramma); suolo letto con un raggio verso il basso; conversione delle coordinate in `MelCoords.h` (metri → centimetri, asse y ribaltato). Comandi provvisori come proprietà, in attesa di SDL3.
- `AMelGameMode`: modalità di gioco predefinita, con il drone come pawn.
- `UMelTerrainLibrary` (solo editor): importazione di un riquadro come Landscape con materiale e strati, alberi e altre forme come istanze; la usa [`tools/ue/make_tile_map.py`](../../tools/ue/make_tile_map.py).
- `UMelSelfTestCommandlet`: autoverifica dentro Unreal (classi, volo in QUOTA, cataloghi, comandi).
- Configurazione: invio dei dati d'uso e delle segnalazioni di crash a Epic disattivato.

## Comandi

```bash
# compilazione dell'editor del progetto
/media/randolph/Data/Epic/UE_5.6/Engine/Build/BatchFiles/Linux/Build.sh MelchiorEditor Linux Development -Project="$PWD/game/Melchior/Melchior.uproject" -waitmutex
# autoverifica
source tools/ue/ue_env.sh && "${UE_ENV[@]}" "$UE_EDITOR_CMD" "$PWD/game/Melchior/Melchior.uproject" -run=MelSelfTest -unattended -nullrhi -stdout
# editor
tools/ue/run_editor.sh "$PWD/game/Melchior/Melchior.uproject"
```

## Mappa di prova e comandi

- `Content/Maps/Prova.umap`, creata da [`tools/ue/make_test_map.py`](../../tools/ue/make_test_map.py) con le sole forme di base del motore: suolo di 400 × 400 m, quattro edifici, una porta da 4 × 3 m, sei pali di una linea elettrica, un rilievo, sole, cielo e foschia. Per rigenerarla: `"$UE_EDITOR_CMD" Melchior.uproject -run=pythonscript -script=tools/ue/make_test_map.py -unattended -nullrhi`.
- Il drone parte dal punto di partenza della mappa, appoggiato al suolo, con la stessa prua. Con World Partition il terreno sotto il punto di partenza può non essere ancora caricato: il drone aspetta che il raggio verso il basso trovi il suolo (al più 10 s) prima di appoggiarsi e di avviare il simulatore.
- Comandi tramite il nostro nucleo (`input/`): gamepad dall'input di Unreal (su Linux viene da SDL) e tastiera di riserva:
  - levette: W/S gas, A/D imbardata, frecce beccheggio e rollio;
  - armamento: Spazio tenuto 1 s con il gas in basso (come il grilletto sinistro);
  - azioni: Tab modalità, F spoletta, R sgancio, C telecamera, O profilo OSD, T tartaruga.
- Opzioni da riga di comando per prove e immagini: `-MelStartAlt=<m>` parte in volo stazionario a quella quota (modalità QUOTA, comandi automatici); `-MelStartX=<m>` e `-MelStartY=<m>` (coordinate del simulatore: est e nord dal centro della mappa) partono da un altro punto; `-MelPitch=<−1…1>` con la partenza in volo lo fa avanzare da solo; `-MelFps` scrive nel registro fotogrammi al secondo e tempi per fotogramma ogni 5 s; `-MelCamPitch=<gradi>` cambia l'inclinazione della telecamera (negativa verso il basso); `-MelScreenshot=<s>` salva `Saved/Immagini/drone.png` dopo s secondi e chiude il gioco.

## Stato (2026-11-26)

- Compilazione in ~35 s senza avvisi; autoverifica 5 su 5 in ~19 s.
- Il gioco parte sulla mappa di prova senza grafica: drone creato e appoggiato al suolo, due minuti di simulazione senza errori.
- Plugin per il trasferimento di file ad Android disattivato, invio dei dati d'uso disattivato.
- Riquadro 01 nel gioco con il rendering vero: il drone parte in volo con `-MelStartAlt` e l'immagine si salva da sola.
- Mappa intera `/Game/Maps/Zarevlia` (World Partition): parte in pochi secondi, 76–78 fotogrammi/s nel caso peggiore a 1080p. Per il profilatore CSV usare `-ExecCmds="csvprofile frames=N"`: `-csvCaptureFrames` all'avvio fa cadere il gioco (asserzione `IsRHIInitialized`).
- Urti con gli oggetti: a ogni fotogramma `FMelObstacleGather` (`MelObstacles.*`) chiede ai componenti istanziati caricati le istanze entro 25 m (`GetInstancesOverlappingSphere`) e le converte in primitive del simulatore (cubo → scatola, cilindro, cono; le chiome come fogliame); l'elenco dei componenti si rilegge una volta al secondo. Il registro segnala l'inizio di ogni urto e l'ingresso in una chioma. Provato contro una casa di Dovzhanyn (urto a 6,3 m/s) e nel bosco (chioma a 10 m/s); nessun costo misurabile sui fotogrammi.
- World Partition: `UMelTerrainLibrary::ConfigureStreaming` imposta celle e distanza di caricamento della griglia principale con la riflessione (le partizioni di `WorldPartitionRuntimeHashSet` non le espongono); alberi e acqua sono attori per cella perché un attore grande quanto la mappa non verrebbe caricato a pezzi.
- Landscape in 5.6, da sapere: i target layer vanno registrati sull'attore **prima** di `Import`, altrimenti la correzione dei pesi del motore (`FixupWeightmaps`) cancella i pesi importati come "strati inutilizzati"; le forme istanziate richiedono materiali con `used_with_instanced_static_meshes`, altrimenti il gioco usa il materiale predefinito.
