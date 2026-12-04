# Nucleo del mondo (`world/`)

Libreria C++20 senza dipendenze (e senza Unreal) che fa vivere Zarevlia anche dove il drone non guarda: tempo, sole, stagioni, meteo, villaggi, logistica e salvataggio. Specifiche: [`design/08`](../design/08_nucleo_del_mondo.md) e [`design/09`](../design/09_fazioni_regia_fronte.md).

| Modulo | File | Contenuto |
|---|---|---|
| Calendario e sole | `calendar` | data dall'inizio della campagna (1° giugno, 05:30, anno 1), ora legale, stagioni, sole a 48,5° N, alba e tramonto |
| Meteo | `weather` | clima continentale: normali mensili, fronti, rovesci, neve, nebbia, vento da ovest e nord-ovest, umidità del suolo e fango; passo di 10 minuti |
| Rete | `network` | strade, ferrovia, ponti con stato, località, linea di contatto; percorsi più rapidi con fango, notte e lato del fronte |
| Villaggi | `settlements` | popolazione e sfollamento, lavori nei campi, mercati, viaggi civili (auto, trattori, autobus) e pattuglie MOI come pedine |
| Logistica | `logistics` | depositi, consumi, ordini, convogli che viaggiano di notte vicino al fronte, riparazione dei ponti, scorte critiche |
| Fronte | `front` | linea di contatto a punti di controllo e settori; si muove solo con uno squilibrio durevole, al più 150 m al giorno entro ±4 km |
| Fazioni | `factions` | formazioni a pedine (forza, fatica, qualità), regia ogni 6 ore: posture, riserve, rotazioni; pressione per settore e attività |
| Guerra elettronica | `electronic` | disturbatori, goniometri e squadre droni con banda, livello, orario e spostamenti |
| Compiti | `tasks` | richieste alla stazione di terra nate dallo stato del mondo, con ciclo di vita ed eventi |
| Zona vicina | `near` | entità entro 3 km da un punto, interpolate fra i passi; colonne dei convogli; persone a piedi procedurali (non entra nel salvataggio) |
| Mondo | `world` | passo fisso di 60 s, scala del tempo, eventi, salvataggio con somma di controllo e tre copie di sicurezza |

I dati stanno in `data/` (CSV generati da [`tools/terrain/world_data.py`](../tools/terrain/world_data.py), più `depositi.csv` e `formazioni.csv` scritti a mano).

## Costruire e provare

```bash
cmake -S world -B world/build && cmake --build world/build -j8
world/build/melworld_tests            # 98 prove; un nome come argomento ne sceglie alcune
world/build/mel_world world/data 30 1 --eventi    # 30 giorni a tempo accelerato, seme 1
```

`-DMELWORLD_MODULES="network;logistics"` compila solo alcuni moduli (sviluppo in parallelo, una cartella `build-<nome>` per ciascuno).

## Regole

- Tutto è deterministico per seme: stesso seme e stessi dati danno lo stesso mondo, a salti o a piccoli passi.
- Villaggi e logistica non chiamano calendario e meteo: il mondo passa loro un contesto già calcolato (`CivilContext`, `LogisticsContext`).
- Ogni modulo ha `serialize()` e `deserialize()` a righe di testo; `World` le riunisce in sezioni e aggiunge la somma di controllo.
- Il contenuto è astratto: scorte, percorsi, tempi e pedine. Un convoglio perso o un ponte abbattuto sono eventi che il gioco comunica (`destroyConvoy`, `setBridgeState`).

## Nel gioco

`UMelWorldSubsystem` (in `game/Melchior`) possiede un `World`, lo fa avanzare a ogni fotogramma, orienta il sole, regola luce, foschia e guadagno della telecamera, dà il vento al simulatore di volo e salva in `Saved/Mondo/mondo.sav`. Opzioni di prova: `-MelMondoNuovo`, `-MelSeme=`, `-MelGiorni=`, `-MelOra=`, `-MelScalaTempo=`.
