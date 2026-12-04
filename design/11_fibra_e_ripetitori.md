# Zarevlia FPV — Drone in fibra e ripetitori nel gioco

Stato: **prima versione** · 2026-12-02. Il drone in fibra funziona ed è provato in volo; i ripetitori sono collegati ma nelle prove non hanno ancora dato un vantaggio.

## Perché

La copertura prevista della stazione ([`design/09`](09_fazioni_regia_fronte.md)) dice che dal campo droni di Gledninsk il comando arriva quasi ovunque, ma il video radio regge solo per un paio di chilometri (analogico ~1,5 km, digitale ~2,3 km), mentre i compiti stanno a 8–13 km, oltre la linea. Il simulatore di volo aveva già fibra ottica e ripetitori (`sim/`, fasi R4 e R5): qui entrano nel gioco.

## Drone in fibra: Vespra-F

- **Allestimento** `-MelDrone=F`, oppure a terra e disarmati dalla stazione (scheda drone, tasto `D`). Bobina Lumafil da 15 km sul dorso: il drone pesa 2,97 kg contro 1,51.
- **Collegamento sul cavo**: comando e video passano dalla fibra finché è intera, immuni ai disturbatori. Drone e stazione **non emettono nulla**: i goniometri avversari non hanno niente da ascoltare e il rischio di localizzazione resta a zero.
- **Fisica del cavo** a ogni passo del simulatore: si svolge, pesa e tira sul punto d'uscita, la bobina si alleggerisce. Il capo a terra sta 5 m dietro la coda.
- **Rotture** come nel modello: tensione, fine bobina, groviglio, eliche. Alla rottura il comando cade (failsafe) e la stazione riporta sulla carta il punto probabile, dai metri di cavo misurati.
- **Stazione**: righe di fibra (srotolata, rimasta, tensione, appoggi), disposizione "Fibra" dell'OSD.
- Prova: 280 s verso ovest a 13 m/s, 3,7 km di cavo, collegamento perfetto, tensione massima 0,4 N. Immagine: [`mappa/w6_fibra.png`](mappa/w6_fibra.png).

Cose che il modello insegna, verificate:

- **Va volato piano.** A tutta velocità (22 m/s, 70 A) i motori del Vespra-F passano i 158 °C e si bruciano dopo circa 107 s: il drone cade con la fibra intera. A 13 m/s regge.
- **Non scendere sul cavo.** Con il cavo dritto sotto il drone, una discesa lo manda nelle eliche. Per questo il capo della fibra parte dietro la coda.

## Ripetitori

- **Allestimento** `-MelRipetitore=1|2`, oppure a terra dalla stazione (tasto `R`): aerostato vincolato Celvo-A a Kosogino (150 m dal suolo, alimentato dal cavo) o ripetitore a terra Torvi-R dietro Yavalivtsi (palo di 8 m, a batteria).
- **Due catene insieme**, diretta e via ripetitore: la stazione usa quella con il video migliore (3 dB di isteresi) e ci passa da sola; l'inseguitore punta le antenne sul ripetitore quando è in uso. La carta mostra il ripetitore e le due tratte.
- **Esito delle prove, onesto**: con le antenne omnidirezionali dei ripetitori il video del drone li raggiunge solo entro circa 2 km. Volando da Gledninsk verso ovest, a 2 km dall'aerostato, la catena via ripetitore non è mai stata migliore della diretta di almeno 3 dB, quindi il passaggio non è scattato. Agganciato per forza a un ripetitore lontano (7,7 km) il video era peggiore del diretto.

## Drone madre: Albatra-M

- **Allestimento** `-MelRipetitore=3`, oppure a terra dalla stazione (tasto `R`, quarta scelta). È l'ala fissa del simulatore (`sim/relay.hpp`, `MotherDrone`): 24 m/s di crociera, autonomia di circa 3 ore, due vani.
- **Trasporto**: decolla dal campo droni con l'FPV nel vano, va 1,5 km dietro Yavalivtsi e orbita a 300 m dal suolo con raggio di 600 m. Il trasferimento dura circa 5 minuti; con la stazione aperta il tasto `T` lo salta (il volo viene calcolato lo stesso, batteria compresa).
- **Orbita legata al compito**: con un compito accettato Albatra-M orbita sulla retta fra la stazione e la zona del compito, 1,5 km prima della zona, e si sposta da solo se il compito cambia (controllo ogni 2 s). Senza compiti resta nell'orbita di attesa dietro Yavalivtsi. Per arrivare a 1,5 km dalle zone in profondità **passa la linea di contatto**: la stazione lo dice in chiaro («orbita OLTRE la linea di 1,4 km») e disegna l'orbita sulla carta. Restando dalla nostra parte si fermava a 4,4 km dalla zona, fuori dalla portata del video. Immagine: [`mappa/w7_orbita_compito.png`](mappa/w7_orbita_compito.png).
- **Esposizione oltre la linea**: un indice astratto da 0 a 100 %, senza armi né sensori modellati. Cresce quando il velivolo è a meno di 1 km dalla linea o oltre; al massimo (da 2 km oltre in poi) lo porta alla perdita in 20 minuti. Mentre il velivolo ripete (emette) conta il goniometro avversario attivo più vicino, quello vero del mondo: l'indice cresce al doppio entro 3 km, in proporzione fino a 8 km, e oltre (o senza goniometri attivi) le emissioni non pesano; la stazione ne mostra la distanza. Si dimezza di notte e con meno di 5 km di visibilità; dalla nostra parte cala in 15 minuti. Al 100 % Albatra-M è **perso**: plana e cade, il ripetitore tace e il collegamento torna diretto. Se l'FPV è ancora nel vano parte il **rilascio d'emergenza**. La stazione mostra indice, posizione rispetto alla linea e minuti che restano. La perdita entra nel registro del mondo (`reparto.perdita`, −150 punti) e si legge nel registro della stazione. Per riaverlo: a terra, tasto `R`.
- **Rilascio**: l'FPV nel vano è spento; **armare lo sgancia**, con la velocità e la prua del velivolo. Un avviso sullo schermo dice quanto manca all'orbita.
- **Ripetitore volante**: dopo il rilascio Albatra-M resta in orbita e ripete comando e video. La stazione passa da sola alla catena migliore, come con gli altri ripetitori, e mostra stato, quota, velocità e autonomia del velivolo.
- **Prova** (`-MelMadreArrivata -MelRilascio=39 -MelVideo=digitale`): rilascio a 7,2 km dalla stazione e 299 m dal suolo; il collegamento passa al ripetitore (video diretto 8 dB, via Albatra-M 18 dB) e resta fra 14 e 18 dB fino a 8,5 km dalla stazione, 10–11 dB a 8,8 km. Comando sempre al 100 %.
- **Modello visibile**: ala alta di 3,7 m, fusoliera a goccia, trave di coda con impennaggi, elica traente, due vani sotto l'ala, antenne e torretta ([`tools/models/aircraft.py`](../tools/models/aircraft.py), 748 triangoli, origine nel baricentro; in `/Game/Modelli/Velivoli/SM_albatra_m`). In gioco segue posizione e assetto del velivolo del simulatore, con la carrozzeria del reparto, e non fa da ostacolo. Anteprima: [`mappa/w7_albatra_m.png`](mappa/w7_albatra_m.png).
- Prova della perdita (`-MelMadreX=17000 -MelMadreY=16300 -MelEsposizione=0.93`, orbita 2,2 km oltre la linea): in 21 s l'indice arriva al 100 %, l'FPV viene sganciato a 300 m dal suolo, il velivolo è perso e il collegamento torna diretto.
- **Compito intero volato** (`-MelOra=10 -MelRipetitore=3 -MelMadreArrivata -MelAccetta -MelRilascio=5 -MelPitch=0.6 -MelVolaAlCompito -MelVideo=digitale`): rilascio a 11,2 km dalla stazione, discesa a 125 m dal suolo, arrivo a 700 m dal centro della zona in circa 2 minuti a 9 m/s, osservazione tenuta fino al 100 %: «Osservazione per l'artiglieria presso Tavolivka» completato (+185 punti). Video via Albatra-M a 13 dB per tutto il compito, a 12,5 km dalla stazione (il diretto lì dà 2–3 dB). Esposizione del velivolo a fine compito intorno al 60 %.
- Cosa ha insegnato la prova: a 300 m dal suolo il vento contrario lasciava all'FPV 2–5 m/s, più in basso 9; con la prima taratura dell'esposizione (10 minuti, goniometri ×3) il velivolo era perso dopo 4 minuti e mezzo, prima di poter finire un compito, quindi ora è 20 minuti e ×2; finito il compito il velivolo tornava subito in attesa e l'FPV restava senza video, quindi ora resta sul posto finché l'FPV è in volo (verificato nel volo intero dal campo droni).
- **Volo intero dal campo droni** (come sopra, senza `-MelMadreArrivata` e con `-MelRilascio=520`, 23 minuti): l'FPV parte nel vano, il collegamento passa al ripetitore a 300 m dalla stazione, Albatra-M arriva in orbita a 11,4 km dopo aver usato 79 Wh, rilascio a 12,2 km, compito completato (+185). A compito finito il velivolo **resta sul posto** (la correzione è verificata), con l'esposizione intorno all'80–90 %; poco dopo è perso e il video dell'FPV passa da solo a «nessun segnale» (−4 dB sul diretto a 12 km). Il comando regge al 100 % per tutto il volo.
- Opzioni di prova: `-MelVolaAlCompito` (con i comandi automatici: prua sulla zona del compito, discesa a 125 m, fermo a 700 m dal centro), `-MelEsposizione=<0–1>` (valore di partenza dell'indice), `-MelAccetta` (accetta da solo il primo compito offerto), `-MelMadreArrivata` (parte già in orbita), `-MelRilascio=<s>` (rilascio automatico, poi volo in QUOTA), `-MelMadreX=`/`-MelMadreY=` (centro dell'orbita in metri di mappa).

## Limiti e prossimi passi

- I ripetitori fissi così come sono non bastano a portare il video radio oltre la linea: lo fa il drone madre. Il rilascio a mano (armando) e il tasto `T` non sono ancora stati provati da una persona, solo il rilascio automatico.
- Il modello di Albatra-M è un segnaposto procedurale, come i mezzi: l'elica è ferma e non ci sono superfici mobili. In gioco è stato visto solo da 12 e da 90 m, sfocato dal movimento. L'esposizione guarda i goniometri avversari veri ma non i reparti a terra (nel mondo non hanno una posizione puntuale). I punti persi sono nel registro, ma un totale del punteggio non esiste ancora. Il rilascio a mano (armando) e il tasto `T` non sono ancora stati provati da una persona; porta un solo FPV (il secondo vano resta vuoto).
- La copertura prevista sulla carta non considera ancora il ripetitore.
- La fibra non si impiglia ancora in alberi ed edifici (gli ostacoli del gioco non le vengono passati) e il cavo non si vede.
- Aerostato e ripetitore non hanno un modello visibile né una pedina nel mondo: non si possono perdere.
