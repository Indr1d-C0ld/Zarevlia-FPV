# Melchior HUD — OSD del visore e modelli della stazione di terra

Fasi H1 e H2 della specifica [`design/05_hud_e_stazione_di_terra.md`](../design/05_hud_e_stazione_di_terra.md) (approvata):
il nucleo C++20 dell'OSD, indipendente da Unreal. Il gioco disegna la griglia prodotta qui con il font Melchior:
in analogico **prima** degli effetti di degrado del video (l'OSD nasce sul drone), in digitale e fibra **dopo**.

```bash
cmake -S hud -B hud/build -G Ninja && cmake --build hud/build && hud/build/melhud_tests
```

## Catalogo

[`design/hud/osd.py`](../design/hud/osd.py) genera e valida tre CSV: 36 elementi, 15 avvisi, 6 disposizioni
(Essenziale, Attacco, Lungo raggio, Fibra, Ricognizione, Addestramento) per le griglie analogica 30×16 e HD 53×20.
Il validatore controlla che ogni elemento stia nella griglia e che non ci siano sovrapposizioni.

## Componenti

| File | Contenuto |
|---|---|
| `osd.*` | catalogo; glifi del font (simboli, 16 frecce, orizzonte a 9 livelli per cella, barre, bussola); impaginazione di numeri, tempi, testi, freccia di casa, bussola, barre, orizzonte artificiale, barre laterali, mirino, riferimento della telecamera inclinata; avvisi per priorità con lampeggio a 2 Hz, tenuta e avvisi fissi; aggiornamento a 12 Hz (analogico) o 20 Hz (digitale); dati congelati e poi trattini senza video negli occhiali; riepilogo dopo il disarmo; reticolo ZRV |
| `gcs.*` | stazione di terra Orvel GCS: mappa di copertura prevista per comando e video alla quota scelta, con terreno e puntamento delle antenne; incrocio dei rilevamenti ai minimi quadrati con ellisse d'errore e scarto dei rilevamenti opposti; misura di direzione con l'analizzatore direttivo e errore legato al rapporto segnale/rumore; stima del rischio di localizzazione con due goniometri ipotetici davanti alla stazione; età dei dati della telemetria; traccia del drone e punto di rottura della fibra dalla misura del riflettometro |
| `sim_feed.*` | adattatore dal simulatore di volo: stima di bordo (non la posizione vera), casa all'armamento, autonomia e efficienza, vibrazioni normalizzate sui giri dei motori, collegamento radio o fibra, spoletta, telecamera |

## Valori di riferimento

- Copertura a 12 m con una collina di 45 m a 800 m: dietro la collina il comando a 868 MHz ha ancora 10 dB di margine ma il video a 5,8 GHz è perso; area inutilizzabile 31% (0% su suolo piatto, 3% a 150 m).
- Tre rilevamenti con 2° di errore a ~2 km: errore medio 77 m, il vero punto cade nell'ellisse al 95% in 190 casi su 200. Con l'analizzatore Orvel su un Vessk-T reale: 99 m.
- Rischio stimato dopo 2 minuti sul posto: localizzazione fra ~3,5 min con 1 W, ~42 min con 100 mW.
- Telemetria 1:8 a 100 Hz: dati vecchi in media 0,04 s con LQ 100%, 0,21 s con LQ 30%.
- Fibra tagliata a 1,1 km lungo il cavo dopo 1,8 km svolti: la GCS colloca il taglio con 1 m di errore.

- GPS falsificato: un salto di 300 m produce uno scarto di 300 m fra GPS e stima e l'avviso GPS INCOERENTE; una deriva di 1 m/s sposta la stima di 31 m in 30 s senza alcun avviso.
- Vibrazioni normalizzate sui giri: eliche sane ~4 (5 con 1 kg di carico), elica sbilanciata ~14; soglia 9.
- Un Vespra-7 in QUOTA in avanti per 8 s: 50 km/h, casa a 75 m esattamente dietro (181°), prua 89°.
