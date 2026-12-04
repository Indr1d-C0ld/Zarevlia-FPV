# 12. Audio

Stato: motori, avvisi e scoppi al 2026-12-04 (codice in `audio/`, 9 test; in gioco con `UMelAudioComponent`).

## Scelta di fondo: sintesi, non campioni

Tutto il suono è sintetizzato in tempo reale dal nostro codice, senza file registrati: niente download, niente licenze, e il suono segue esattamente il simulatore. I campioni restano una possibilità solo per l'ambiente a terra (vento fra gli alberi, uccelli, mezzi lontani), da decidere più avanti.

## Cosa si sente

| Suono | Da cosa dipende |
|---|---|
| Motori ed eliche | Giri veri di ogni rotore: frequenza di passaggio delle pale (giri/60 × pale) con le sue armoniche, sibilo del motore, fruscio a larga banda che cresce con la spinta. Quattro rotori con giri diversi battono fra loro, come nella realtà |
| Elica rovinata | La scheggiatura (`propChip`) fa crescere la vibrazione alla frequenza dell'albero: si sente un ronzio grave e ruvido |
| Elica che tocca | Scariche di rumore al ritmo delle pale |
| Aria | Rumore grave che sale di livello e di tono con la velocità rispetto all'aria (vento compreso) |
| Chioma | Fruscio acuto mentre il drone è dentro una chioma |
| Urti e schianto | Colpo di rumore e botta grave; il volume segue la velocità d'impatto |
| Toni dei regolatori | Accensione, armamento (tre note a salire), disarmo (due a scendere), cambio di modalità |
| Allarmi | Failsafe (tre toni acuti e uno più basso), collegamento tornato, batteria bassa (due toni ogni 12 s sotto 3,5 V per cella), nessun segnale video |
| Stazione di terra | Compito offerto, compito concluso, perdita del reparto |
| Drone madre | Elica bipala e motore: forte nel vano, poi cala con la distanza; colpo sordo al rilascio |
| Video analogico | Fruscio negli occhiali, proporzionale al rumore del video |

## Scoppi, crolli, incendi (2026-12-04)

- **Scoppio** (`Synth::blast`): schiocco secco di dodici millisecondi, corpo di rumore sotto il chilohertz, colpo grave che scende da un centinaio di hertz a una quarantina, coda di rombo per un paio di secondi, e un'eco del terreno qualche decimo dopo, più debole e più sorda.
- **Distanza dall'ascoltatore**: il suono arriva con il suo ritardo (343 m/s: un secondo a 343 m), cala con l'inverso della distanza oltre i 25 m e perde gli acuti per primi (da 12 kHz vicino a poche centinaia di hertz oltre il chilometro). Da lontano resta un tonfo sordo; oltre qualche chilometro nulla.
- **Vampata** di un serbatoio: un soffio grave senza schiocco. **Crollo**: un rombo che monta in tre decimi e dura più di due secondi, con i colpetti dei detriti che si diradano.
- **Incendio vicino** (`State::fire`): rombo sordo che respira e crepitio di schiocchi radi; pieno entro una ventina di metri, nulla oltre 250.
- Nell'ascolto a bordo l'ascoltatore è il drone, in quello realistico la stazione: lì uno scoppio a otto chilometri non si sente.

## Motori dei mezzi a terra (2026-12-04)

- **Cosa**: i mezzi **in marcia** (convogli, colonne, mezzi che si disperdono) si sentono come diesel a sei cilindri: la nota degli scoppi (tre a giro: 70 Hz a 1400 giri) con le armoniche, il mezzo ordine che dà il battito irregolare, e il rumore della combustione che pulsa con gli scoppi. I mezzi fermi hanno il motore spento.
- **Quanto**: pieno entro una trentina di metri dall'orecchio, poi cala con il quadrato della distanza; oltre 400 m non si sente. Più mezzi si sommano. I giri seguono la velocità del mezzo più vicino (1100–1900).
- **Dove**: `State::engines` e `State::engineRpm`; in gioco `UMelWorldSubsystem::EngineLevelAt`, dallo stesso orecchio di scoppi e incendi (il drone, o la stazione nell'ascolto realistico).
- **Verifica**: test `audio_motori_dei_mezzi_a_terra` (livello che segue la vicinanza, timbro grave); in gioco, a 40–50 m da una colonna in marcia il registro dà livello 0,43–0,54 a 1275 giri. Timbro approvato all'ascolto della demo.

## Volumi per gruppo (2026-12-04)

`State::droneVolume`, `ambientVolume`, `blastVolume`, `cueVolume` (0–1,5), applicati prima del limitatore: drone (motori, eliche, cicalino), ambiente (vento, chiome, drone madre, mezzi a terra, incendi, fruscio del video), scoppi e crolli, avvisi. Si regolano dalle impostazioni del profilo. Test `audio_volumi_per_gruppo`: senza il drone il livello scende a meno di metà, senza l'ambiente resta sopra metà, a zero tutto tace, gli scoppi a zero non si sentono.

## Ascolto

- **A bordo** (predefinito): il pilota sente il drone come se il microfono fosse sul telaio, a qualunque distanza. Non è realistico per un collegamento video senza audio, ma è ciò che serve per volare «a orecchio»: il gas si sente.
- **Realistico** (`-MelAudio=realistico`): il drone si sente solo vicino alla stazione, con la legge dell'inverso della distanza e l'assorbimento dell'aria (pieno entro 15 m, circa un dodicesimo a 150 m, nulla oltre il chilometro). Avvisi e allarmi restano, perché vengono dalla stazione e dagli occhiali.

Opzioni: `-MelSenzaAudio`, `-MelAudio=realistico`, `-MelVolume=<0–2>`.

## Struttura

- `audio/` (`mel::audio`): `Synth` riceve uno `State` (giri, sbilanciamento, velocità dell'aria, guadagni) e gli eventi (`Cue`), e scrive campioni mono fra −1 e 1 con un limitatore morbido. Nessuna dipendenza.
- `UMelAudioComponent` (Unreal): componente di sintesi che fa girare `Synth` nel filo dell'audio; il pawn aggiorna lo stato a ogni fotogramma e riconosce gli eventi confrontando la telemetria con il fotogramma precedente.
- `audio/build/melaudio_demo uscita.wav` scrive 68 s da ascoltare fuori dal gioco: volo, schianto, scoppi a 20, 150 e 600 m, vampata, incendio, crollo, e i motori dei mezzi (una colonna che passa sotto, poi un mezzo solo più veloce). Una copia pronta sta in `design/audio/demo_suoni.wav` (fuori dal repository).

## Verifica

- Test: silenzio a motori fermi; un rotore a 9000 giri con elica tripala dà la componente dominante a 450 Hz; il livello cresce con i giri; mai oltre ±1 anche con tutto al massimo; il vento cresce con la velocità; ogni evento comincia e finisce; guadagno dell'ascolto realistico.
- In gioco (volo automatico a 60 m, 12 m/s): circa 47 blocchi al secondo generati, giri attorno a 11 200, livello efficace 0,18 a volume pieno.
- **Ascolto** (2026-12-04): la demo di 68 s (volo, schianto, scoppi, vampata, incendio, crollo, motori dei mezzi) è stata ascoltata e approvata. Resta da giudicare in gioco: i volumi relativi durante il volo vero e l'ascolto realistico.

## Da fare

- Ambiente a terra (eventuali campioni liberi, con conferma prima di scaricarli).
- Stereo e posizione nello spazio per l'ascolto realistico.
- Cicalino di ricerca sul pad (croce in giù): il suono c'è, manca il comando.
- Regolazione del volume in gioco, non solo all'avvio.
