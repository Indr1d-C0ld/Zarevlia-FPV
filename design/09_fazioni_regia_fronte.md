# Zarevlia FPV — Fazioni, regia e fronte dinamico (fase W4)

Stato: **realizzato** il 2026-12-01 con le scelte consigliate (l'utente ha chiesto di procedere). Ogni scelta resta modificabile.

W4 dà una volontà alle due parti del mondo di [`design/08`](08_nucleo_del_mondo.md): ciascuna fazione ha una regia che distribuisce le forze, la linea di contatto si muove (poco) secondo l'equilibrio, la guerra elettronica è fatta di attori che cambiano posto e la stazione di terra riceve compiti che nascono dallo stato del mondo. Tutto resta **astratto**, come stabilito in `design/06`: forze, pressione, fatica e scorte sono indici; nessun modello di armi, di effetti o di perdite.

## 1. Fronte dinamico

- La linea di contatto di `design/07` diventa una spezzata di **punti di controllo** (i 13 dei dati), ciascuno con uno **spostamento** lungo la normale, positivo verso Kestria, limitato a ±4 km (la fascia del fronte).
- Ogni tratto è un **settore** con la pressione delle due parti. La pressione è forza in linea × efficienza delle scorte × postura × condizioni (fango, neve e notte frenano chi preme).
- Il fronte è **congelato** per natura: un punto si muove solo se lo squilibrio dura (giorni) e supera una soglia, e mai più di ~150 m al giorno. Una regolarizzazione tiene la linea senza pieghe strette.
- Quando una località cambia lato esce un evento; rete, percorsi dei convogli e lato delle località seguono la linea nuova.

## 2. Fazioni e regia

- **Formazioni** come pedine: compagnie di fanteria, batterie (appoggio, come moltiplicatore astratto della pressione), riserve. Ognuna ha forza 0–1, fatica 0–1, posto (settore o località) e stato (in linea, riserva, riposo, in movimento).
- **Dottrina** approvata in `design/01`: l'Unione è di massa (più formazioni, più appoggio, più guerra elettronica, meno qualità); Kestria è piccola e professionale (meno formazioni, più qualità, difesa in profondità: bonus a chi tiene).
- **Regia**: ogni 6 ore decide la postura di ogni settore (tenere, premere, alleggerire), manda le riserve dove la linea cede, ruota le formazioni stanche, e riduce le pretese quando le scorte dei propri depositi calano. Ne esce il livello di **attività** di ciascuna parte, che regola i consumi della logistica.
- **Logoramento astratto**: la forza delle formazioni in linea cala con la pressione avversaria e si ricostituisce a riposo, più in fretta con le scorte piene.
- Il gioco comunica alla regia gli esiti delle sortite come **effetti astratti** su un settore (per esempio "appoggio avversario ridotto per 12 ore"): nessun calcolo di danni nel nucleo.

## 3. Guerra elettronica e squadre droni nel mondo

- **Disturbatori**, **goniometri** e **squadre droni** sono attori con posizione, lato, banda (900 MHz, 2,4 GHz, 5,8 GHz, navigazione satellitare), livello di potenza 1–3 e orario di attività.
- Stanno fra 1 e 6 km dalla linea, dal proprio lato, vicino a strade e abitati; **si spostano** ogni 1–3 giorni e quando la linea si muove. L'Unione ne ha di più (dottrina); le squadre droni di Kestria sono molte e sparse.
- Il gioco segna un attore come **scoperto** quando il giocatore lo localizza; uno scoperto cambia posto prima.
- In Unreal diventeranno i disturbatori e i goniometri del modello radio già scritto (`sim/`, fase R3).

## 4. Compiti emergenti

- Tipi: **ricognizione** di un settore, **sorveglianza** di un incrocio, **scorta** di un convoglio, **ricerca di un disturbatore**, **osservazione per l'artiglieria** (tenere un punto inquadrato per alcuni minuti).
- Nascono dallo stato del mondo: un settore sotto pressione, un convoglio diretto vicino alla linea, una scorta critica, un'emissione nuova. Al più 5 offerti insieme, con priorità e scadenza.
- Il giocatore accetta, ignora o agisce da sé; il gioco riferisce l'avanzamento. Esiti: completato, fallito, scaduto, annullato (il soggetto non esiste più). Ogni passaggio è un evento (`compito.*`) con il tipo di missione, per statistiche e achievements.
- Un compito completato produce un effetto astratto sulla regia (§2).

## 5. Nel mondo e nel salvataggio

Fronte, formazioni, attori elettronici e compiti entrano nel passo del mondo (regia ogni 6 ore, fronte ogni ora, attori ogni 10 minuti, compiti ogni 5 minuti) e nel salvataggio. Le prove a tempo accelerato controllano che in un mese senza giocatore la linea resti nella fascia e nessuna parte crolli, che una parte senza rifornimenti ceda terreno, e che il mondo resti deterministico.

## 6. Realizzazione (2026-12-01)

- Quattro moduli nuovi in [`world/`](../world/README.md): `front`, `factions`, `electronic`, `tasks`, integrati nel passo e nel salvataggio del mondo (versione 2). 86 prove in tutto.
- Schieramento iniziale in `world/data/formazioni.csv`: 55 formazioni (l'Unione più numerosa, Kestria con più qualità), 12 settori, 39 attori elettronici.
- Senza giocatore il fronte resta congelato: circa 150 m di spostamento massimo in un anno. Con il ponte sud abbattuto per 45 giorni Kestria resta senza scorte e la linea si sposta in media di circa 2 km.
- Compiti: circa 10 offerte al giorno, al più 5 insieme. Un compito completato dà all'Unione un vantaggio temporaneo nel settore (ricognizione e sorveglianza +15% per 12 ore, osservazione +25% per 6 ore, disturbatore trovato −10% a Kestria per 12 ore).
- Il gioco parla al mondo con `acceptTask`, `declineTask`, `reportTask`, `failTask`, `markDetected` e `applyEffect`.

Limiti noti, da riprendere:

- lo sfollamento dei villaggi e la distanza dei depositi dal fronte restano quelli della linea iniziale;
- la regia non attacca ancora il giocatore (squadre droni e goniometri avversari sono solo posizioni): arriverà con la zona vicina (W5);
- il registro degli eventi è dominato dagli spostamenti e dalle accensioni degli attori elettronici (circa 10 al giorno ciascuno).

## 7. Nel gioco (2026-12-01)

- **Radio vera sul drone**: comando Ondalink LR a 868 MHz e video analogico a 5,8 GHz verso la stazione di terra, che sta nel punto di partenza. Se il comando cade interviene il failsafe del controllore di volo; il video degradato si vede come neve e perdita di colore.
- **Guerra elettronica dal mondo**: i disturbatori del mondo diventano quelli del modello radio (tipo dal catalogo di fantasia, banda dal mondo, 2–12 W secondo il livello), accesi e spenti come decide il mondo; i goniometri di Kestria ascoltano le nostre emissioni. Il disturbo del GPS arriva ai sensori del drone. I disturbatori dell'Unione entro 3 km dal campo droni restano spenti (coordinamento col reparto).
- **OSD a schermo**: la griglia di caratteri del nucleo `hud/` disegnata sull'immagine, con i dati del volo e della radio.
- **Pannello della stazione** (in alto a sinistra, `G` lo nasconde): data, ora e meteo del mondo, compiti con distanza, rotta, scadenza e avanzamento, ultimi eventi noti all'Unione. `N` sceglie il compito, `Invio` lo accetta, `Backspace` lo rifiuta (croce direzionale: sinistra e giù).
- **Avanzamento dei compiti dal volo**: area coperta dentro la zona (ricognizione), secondi con il punto inquadrato entro 1,5 km (sorveglianza, osservazione continua), secondi entro 800 m dal convoglio (scorta), 20 secondi entro 500 m da un disturbatore acceso (ricerca: lo segna come scoperto). Vale anche per i compiti non accettati, se il lavoro viene fatto.
- **Partenza** dal campo droni di Gledninsk, prua a ovest (`-MelPartenzaMappa` per il centro della mappa; `-MelSenzaHud` per immagini pulite). Immagine: [`mappa/w4_stazione_e_osd.png`](mappa/w4_stazione_e_osd.png).

Limiti di questa prima versione:

- la ricerca del disturbatore è per vicinanza, non ancora con analizzatore di spettro e goniometria della stazione;
- se i goniometri avversari localizzano la stazione esce solo un avviso nel registro.

### Aggiornamento del 2026-12-01: terreno e antenne

- **Il terreno scherma le onde radio.** Il gioco carica le quote a 50 m della mappa (`world/data/quote_50m.bin`, da `tools/terrain/coarse_dem.py`) e per ogni collegamento costruisce il profilo fra i due punti: diffrazione sugli spigoli del terreno e attenuazione dei boschi (chiome spoglie d'inverno) con il modello di `sim/`. I disturbatori lontani dietro i rilievi non arrivano più al campo droni; gli apparati stanno alla quota vera del loro posto.
- **Inseguitore d'antenna** della stazione: le antenne direttive seguono il drone in azimut ed elevazione, a 30°/s.
- **Il video debole non era un errore.** A 250 m il collegamento è pulito in volo livellato (SNR 33–35 dB); cala di ~10 dB quando il drone vola via inclinato in avanti e alto, perché la stazione entra nel cono d'ombra delle antenne di coda. È il comportamento voluto del modello. La grana sullo schermo ora cresce col quadrato del rumore: lieve quando il collegamento è appena imperfetto.
- **Corretto un urto fantasma**: gocce di pioggia e fiocchi di neve (istanze di un cubo) finivano fra gli ostacoli del simulatore e potevano far cadere il drone; ora sono escluse (`MelNonOstacolo`).

Resta da fare: edifici come schermo (le quote a 50 m non li contengono) e misura del costo del calcolo a macchina libera.

### Aggiornamento del 2026-12-01: font Melchior dell'OSD

- **Font nostro**, come chiede `design/05`: 169 glifi di 12×18 pixel bianchi bordati di nero, disegnati da [`tools/hud/font.py`](../tools/hud/font.py) senza font di terzi (lettere su matrice 5×7, sigle delle unità su matrice 3×5, simboli con primitive). Atlante in `design/hud/font_melchior.png`, importato come `/Game/HUD/T_OsdFont` (`tools/ue/import_osd_font.py`).
- L'HUD disegna la griglia cella per cella con l'atlante: batteria, tempo di volo, satelliti, freccia verso casa, mirino, barre laterali, orizzonte.
- **L'OSD segue il video**: con il segnale debole le righe tremano di lato e i caratteri si perdono nella neve, come in un visore analogico.
- Avvio del gioco: `tools/ue/run_game.sh`.


### Aggiornamento del 2026-12-01: stazione di terra Orvel GCS e comandi rapidi

- **Stazione di terra a schermo intero** (`M`, o la levetta destra premuta; `-MelGcs` per le prove). Con la stazione aperta il drone continua da solo nella modalità corrente con le levette al centro, come deciso in `design/05`.
  - **Carta topografica** generata da script ([`tools/hud/carta.py`](../tools/hud/carta.py)): rilievo, curve di livello, boschi, acque, strade, ferrovia, ponti, edifici. Sopra, il gioco disegna il **reticolo ZRV** a quadrati di 1 km, la linea di contatto com'è adesso, le località, la stazione con il fascio delle antenne, il drone con la prua e la **traccia di volo**, le zone dei compiti, i convogli dell'Unione, le pattuglie MOI, i disturbatori nostri e quelli avversari già localizzati. `+` e `-` (o i dorsali) cambiano l'ingrandimento da 32 a 2 km; `V` passa dalla vista sul drone alla vista larga.
  - **Collegamenti**: LQ, RSSI e SNR del comando, SNR del video, distanza, puntamento delle antenne, disturbo; grafici degli ultimi 60 s.
  - **Analizzatore di spettro** sulle quattro bande (comando 868 MHz, GNSS, 2,4 GHz, video 5,8 GHz) con la cascata, dal modello radio vero: si vedono le nostre emissioni e i disturbatori in portata.
  - **Rischio di localizzazione**: tempo sulla posizione, errore stimato e tempo previsto prima di essere localizzati, con l'invito a spostarsi.
  - **Compiti** con coordinate ZRV, raggio e testo; **registro** degli eventi in basso.
- **Comandi rapidi del pad** ora collegati: disposizione dell'OSD (sei disposizioni: Essenziale, Addestramento, Attacco, Ricognizione, Lungo raggio, Fibra), canale video R1–R8, modo della telecamera (giorno o bassa luce).
- Immagine: [`mappa/w4_orvel_gcs.png`](mappa/w4_orvel_gcs.png).


### Aggiornamento del 2026-12-02: il resto dell'HUD

- **Tre schede** nella stazione (`1`, `2`, `3`; dal pad `Back` le scorre): collegamenti, missione, drone.
- **Copertura prevista** sulla carta (`K`: a 20, 50 o 120 m dal suolo, poi spenta): per ogni cella di 250 m entro 6 km dalla stazione, con il terreno della mappa e le antenne puntate verso la cella (la stazione ha l'inseguitore). Si colora solo dove non va bene: giallo video degradato, arancione video perso, rosso comando perso. Attorno a Gledninsk a 50 m: comando quasi ovunque, video analogico buono entro ~1,5 km.
- **Goniometria** (`B`): la stazione prende un rilevamento per banda con l'antenna direttiva; sulla carta compare la linea con il ventaglio dell'incertezza. L'incrocio e l'ellisse dell'emittente stimata si calcolano quando ci sono rilevamenti da posti distanti almeno 200 m.
- **Scheda missione**: compiti con coordinate ZRV, **regole d'ingaggio** attorno al drone (civili entro 300 m, osservatori MOI entro 500 m, abitato più vicino), rilevamenti presi.
- **Scheda drone**: tutti i valori del catalogo dell'OSD come arrivano in telemetria, stato di fibra e ripetitori, **registro di volo** con quota, velocità e corrente degli ultimi 60 s.
- **Menu rapido in volo** (`Q` o dorsale sinistro tenuto): mostra i comandi a croce con i valori attuali. **Potenza del trasmettitore video** a 25, 200 o 600 mW (`P`, o `X` col menu aperto): cambia davvero il collegamento.
- **Video digitale** (`-MelVideo=digitale`): collegamento Ondalink D58 e OSD in alta definizione (53×20) a tutto schermo, che non si sporca col segnale.
- **Carta a 4096 pixel** (7,8 m per pixel), generata fuori dal repository in `Melchior-dati/hud`.
- Prove: `-MelGcsScheda=<0..2>`, `-MelGcsProva` (copertura e rilevamento dopo 20 s).

**Prestazioni** misurate a macchina libera il 2026-12-01, 1080p sopra Lavryshopil con 93 entità vicine: 75 fotogrammi/s con tutto acceso, 109 senza nuvole (le nuvole costano ~31%), 75 senza zona vicina (mezzi e persone non pesano), 79 con cielo coperto e pioggia, 72 con la stazione aperta.

Limiti rimasti:

- la stazione non si può ancora spostare, quindi l'incrocio dei rilevamenti non è mai stato visto in azione; nella prova da Gledninsk nessun disturbatore era in portata (0 rilevamenti);
- il video digitale non ha ancora gli effetti del degrado (blocchi, immagine ferma): l'OSD passa a "dati vecchi" ma l'immagine resta pulita;
- le pagine di ripetitori, fibra e batterie mostrano solo lo stato (il Vespra-7 non li usa); inventario delle batterie, danni persistenti e riparazioni aspettano la campagna;
- il tablet nel mondo di gioco fra una sortita e l'altra, l'editor delle disposizioni e la riproduzione del volo non ci sono;
- l'identificazione positiva nella lista delle regole d'ingaggio è solo un promemoria.

### Aggiornamento del 2026-12-02: OSD rifinito

- **Barre laterali continue**: prima erano tre glifi a pezzi che lasciavano vuoti fra una cella e l'altra. Ora ogni cella porta l'asta intera e una tacca, in tre fasi: l'asta non si interrompe e le tacche scorrono insieme (a sinistra con la velocità, a destra con la quota).
- **Caratteri rifiniti**: le lettere nascono ancora dalla matrice 5×7, ma il raddoppio arrotonda le diagonali al pixel (`tools/hud/font.py`, regola EPX). Il video digitale usa un secondo atlante in alta definizione (`T_OsdFontHD`, contorni arrotondati); l'analogico resta a pixel, come un generatore di caratteri vero.
- **Disposizione "Completo"**, predefinita (30 elementi; "Completo fibra" sul Vespra-F): bussola e prua, LQ, RSSI, SNR, modalità, gas, tempo di volo, satelliti, potenza e canale del video, temperatura dei motori, ripetitore, orizzonte con barre e mirino, riferimento della telecamera, avvisi, autonomia, casa, tensione del pacco e per cella, potenza, carica consumata, corrente, spoletta, variometro, quota, velocità, coordinate ZRV. Le altre disposizioni restano, si scorrono dal pad.
- **Riquadro dei compiti chiuso in partenza**: una riga sottile in alto, sopra l'OSD; `G` lo apre. Prima copriva LQ e RSSI.
- L'avviso di Unreal sul driver video non aggiornato è spento (`r.WarnOfBadDrivers=0`): fermava il gioco in attesa di un clic.
- Immagini: [`mappa/w7_osd_completo.png`](mappa/w7_osd_completo.png) (analogico), [`mappa/w7_drone_madre.png`](mappa/w7_drone_madre.png) (digitale, dal vano del drone madre).

### Aggiornamento del 2026-12-02: il video digitale degradato si vede

Prima il video digitale restava perfetto fino a sparire dal registro: nessun segno a schermo. Ora segue il modello radio (`VideoQuality`: blocchi da 10 a 7 dB, immagine ferma sotto 7, persa sotto 6).

- **Blocchi**: l'immagine perde dettaglio (resa a risoluzione più bassa, fino al 28 %), compaiono macroblocchi che cambiano sei volte al secondo e il quadro si aggiorna a scatti, fino a quattro volte al secondo.
- **Immagine ferma**: resta l'ultimo quadro arrivato; il volo continua sotto.
- **Nessun segnale**: schermo nero con la scritta degli occhiali. L'OSD resta nitido, perché lo sovrappongono gli occhiali.
- **Riga di stato degli occhiali**, in basso al centro: flusso (da 25 a 3 Mbit/s) e ritardo (28 ms più fino a 60 con i blocchi).
- `-MelProvaVideo=<0–1>` forza i blocchi dopo 8 s; 2 = immagine ferma, 3 = nessun segnale.
- **Verifica in volo** (`-MelVideo=digitale -MelVtx=200 -MelStartAlt=60 -MelPitch=0.6 -MelFotoVideo=2`, verso ovest da Gledninsk a 8 m/s): video pulito fino a 1,1 km, **blocchi a 1119 m** (9,8 dB), **immagine ferma a 1611 m** (7,0 dB). Con 25 mW il fermo arriva subito, a 58 m, perché a 60 m di quota il drone è quasi sulla verticale delle antenne direttive della stazione: è un effetto del modello, non un errore. Immagine del quadro fermo: [`mappa/w7_video_digitale_fermo.png`](mappa/w7_video_digitale_fermo.png).
- Il registro segna ogni passaggio di stato del video digitale. Opzioni di prova: `-MelVtx=25|200|600` (potenza video alla partenza), `-MelFotoVideo=<0–1|2|3>` (immagine quando il volo arriva da solo a quel grado, poi uscita).
- Limiti: i macroblocchi sono riquadri grigi sovrapposti, non pezzi dell'immagine vera; il passaggio a «nessun segnale» è stato visto solo forzato.
- Immagini: [`mappa/w7_video_digitale_blocchi.png`](mappa/w7_video_digitale_blocchi.png), [`mappa/w7_video_digitale_perso.png`](mappa/w7_video_digitale_perso.png).

### Aggiornamento del 2026-12-02: punteggio del reparto e schermata dei comandi

- **Punteggio**: il mondo somma i premi dei compiti completati e toglie il costo delle perdite (`World::score()`, `tasksCompleted()`, `losses()`). Si aggiorna dagli eventi, si salva col mondo nella riga `PUNTI` (i salvataggi più vecchi ripartono da zero) e non conta due volte lo stesso evento. Si legge nella riga sottile in alto durante il volo e nella scheda «Missione» della stazione, con compiti completati e mezzi persi.
- **Schermata dei comandi**: `H`, oppure Start da solo sul pad (Back + Start resta la spoletta); `-MelComandi` la apre all'avvio. Tre colonne (cosa, tastiera, pad) per volo, schermo e radio, stazione di terra. Immagine: [`mappa/w7_comandi.png`](mappa/w7_comandi.png).
- Limiti: la schermata è scritta a mano e va tenuta allineata ai comandi veri. Il canale video ha ora il tasto `X`.


## Ingaggio e regole d'ingaggio (2026-12-03)

Sesto tipo di compito: **ingaggio di un punto designato**. Il comando autorizza lo sgancio del carico su un punto oltre la linea di contatto (da 0,8 a 3 km), solo con luce e buona visibilità perché il punto va riconosciuto a vista. La zona autorizzata ha un raggio di 40 m.

- **Carico**: 0,6 kg sotto il drone (`-MelCarico=0.6`, oppure `L` nella stazione di terra, a terra e disarmati). Cambia massa, baricentro, inerzia, gambe e autonomia (2,11 kg e 23 minuti di hovering invece di 1,51 kg e 37).
- **Spoletta**: `F` o Back + Start tenuti mezzo secondo la armano o la mettono in sicura; lo stato è sull'OSD e nella scheda del drone. Lo sgancio (`R` o grilletto destro) funziona solo a spoletta armata.
- **Sgancio**: il simulatore toglie il carico all'istante (il drone ha un sussulto di circa 30 cm e il gas di hovering cala dal 41 al 34 %). Il carico cade in caduta libera con la velocità che aveva il drone.
- **Esito**, quando il carico tocca terra:

| Dove cade | Esito |
|---|---|
| Dentro la zona di un ingaggio accettato | compito completato, premio in punti; il mondo riduce la pressione di Kestria nel settore per 8 ore |
| Con un ingaggio accettato, ma fuori zona | compito fallito e violazione delle regole d'ingaggio: −100 punti |
| Senza alcun ingaggio accettato | violazione delle regole d'ingaggio: −200 punti |

Le violazioni sono eventi `reparto.violazione` nel registro del mondo, contate a parte dalle perdite e salvate col punteggio.

Stato: in questo passo l'esito dipende solo dal punto di caduta. Il passo successivo, chiesto il 2026-12-03, è il **modello a parti** dei bersagli con il riquadro di analisi del colpo (design/13).

Prove: `mondo_ingaggio_e_regole` (mondo), `sgancio_del_carico_alleggerisce_il_drone` (simulatore); in gioco `-MelCarico=0.6 -MelIngaggio -MelVolaAlCompito -MelSganciaSulCompito -MelStartAlt=120`.
