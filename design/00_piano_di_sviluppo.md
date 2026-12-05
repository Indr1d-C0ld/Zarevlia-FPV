# 00 — Piano di sviluppo

Stato al 2026-12-04. Questo documento tiene insieme ciò che è fatto, ciò che è in corso e ciò che è in programma; i dettagli stanno nei documenti numerati.

## Fatto o in corso

| Blocco | Stato | Documento |
|---|---|---|
| Modello di volo, energia, danni del drone | fatto (`sim/`) | [03](03_modello_di_volo.md) |
| Radio, guerra elettronica, fibra, ripetitori | fatto | [04](04_radio_e_guerra_elettronica.md), [11](11_fibra_e_ripetitori.md) |
| OSD e stazione di terra | H1–H3 fatte; H4 (editor delle disposizioni) e H5 (registro di volo) da fare | [05](05_hud_e_stazione_di_terra.md) |
| Mondo: calendario, meteo, rete, logistica, fronte, fazioni, compiti | fatto (`world/`) | [06](06_mondo_sandbox.md)–[10](10_zona_vicina.md) |
| Audio sintetizzato | fatto, demo approvata all'ascolto | [12](12_audio.md) |
| Danno a parti, effetti, strutture a pezzi, conseguenze salvate | fatto il grosso; restano i punti in fondo al documento | [13](13_danno_a_parti.md) |
| Missioni, briefing, debriefing | primo passo | [14](14_missioni.md) |
| Mezzi da combattimento, colonne, figure a piedi | fatto | [15](15_mezzi_da_combattimento.md) |
| Attacco in prima persona con la carica d'urto | primo passo; da provare a mano | [16](16_attacco_in_prima_persona.md) |
| Statistiche e achievements: catalogo e motore | catalogo approvato (al 2026-12-04: 112 statistiche e 475 achievements, 30 gradi) e motore C++ fatto (`stats/`, 20 test); **collegati al gioco il 2026-12-04** (34 eventi su 58, con le condizioni del volo, profilo salvato, avvisi); mancano schermate e resto degli eventi | [02](02_statistiche_e_achievements.md) |

## In programma: interfaccia di gioco (richiesta del 2026-12-04)

Oggi il gioco parte direttamente in volo e si regola da riga di comando. Serve l'interfaccia «fuori dalla finzione» prevista in [05](05_hud_e_stazione_di_terra.md) §2: menu, profili, impostazioni, statistiche, achievements. Tutto locale, niente servizi online (come deciso in [02](02_statistiche_e_achievements.md)).

### M1 — Menu di gioco

- **Menu principale** all'avvio: continua, nuova campagna, volo libero, addestramento, missioni, hangar e officina, profilo, statistiche, achievements, impostazioni, comandi (il manuale), esci.
- **Menu di pausa** in volo: riprendi, impostazioni, comandi, torna alla base, esci al menu. Il mondo si ferma (in una partita a giocatore singolo).
- Navigabile per intero con il **pad** e con la tastiera; le opzioni da riga di comando restano per le prove.
- Schermate di caricamento con lo stato del mondo (data, meteo, fronte).

**Primo passo fatto il 2026-12-04** (`MelMenu.cpp`, disegnato sul Canvas dell'HUD come il resto dell'interfaccia: nessuna risorsa UMG). Menu principale all'avvio quando non ci sono opzioni di prova sulla riga di comando (`-MelMenu[=profili|statistiche|achievements|pausa]` lo forza); menu di pausa con **Esc** o con **Start** sul pad (deciso il 2026-12-04: tocco breve di Start da solo; Back + Start tenuti resta la spoletta; i comandi si aprono dal menu). Mentre il menu è aperto il mondo non avanza, il volo è fermo e il drone tace. Voci: vola, profili, statistiche, achievements, comandi, esci. Schermate: **profili** (elenco, usa dalla prossima partita, N nuovo, C copia, R rinomina con il nome scritto da tastiera, Canc due volte cestina), **statistiche di carriera** per categoria (112 voci, tempi e distanze scritti per esteso), **achievements** per categoria (475, con sblocco, punti, barra d'avanzamento; quelli nascosti restano «???»). Tastiera e pad (croce, A, B, LB e RB). Viste in immagine le quattro schermate (`design/mappa/w22_menu_*.png`). **Non provato: la navigazione** (non posso premere i tasti nelle prove automatiche), la scrittura dei nomi, il menu di pausa in volo. Aggiunti poi lo stesso giorno: **nuova campagna**, **impostazioni**, **statistiche globali**, **ultima sortita** e **volo libero** (ora, drone, carico, danni; stesso mondo della campagna, che non viene toccata; «Vola» riporta alla campagna). Dopo un ricaricamento chiesto dal menu si va dritti in volo. Provato con `-MelRicaricaDopo=6`: il livello si ricarica in volo libero di notte con la carica d'urto, la campagna è salvata prima e non dopo. **Addestramento** (stesso giorno): nel volo libero si può accendere il **percorso a porte**, otto porte su un anello di circa 350 m attorno alla partenza, da passare in ordine; la prima è partenza e traguardo. La porta da passare è accesa; a schermo porta, giro, tempo, giro migliore e dove sta la prossima (distanza, gradi a destra o a sinistra, più in alto o in basso). Le porte non sono ostacoli. Contano per le statistiche di addestramento (porte superate, giri, giro più veloce, corsi completati). Provato con un volo automatico (`-MelPercorsoDiProva=3`): due giri in 26 s, 17 porte, corso completato (`design/mappa/w23_percorso_a_porte.png`). **Non provato**: il percorso volato a mano e l'accensione dalla schermata. **Schermata di caricamento** (stesso giorno): finché il terreno sotto il punto di partenza non è caricato, al posto del video c'è lo stato del mondo in cui si entra: profilo e grado, sessione (campagna con preset e seme, volo libero, o prova), data e meteo, convogli e formazioni dei due lati, spostamento del fronte (`design/mappa/w22_caricamento.png`, tenuta a schermo con `-MelCaricamento=30`). Non visto: quanto dura davvero in un avvio normale. **Mancano**: altri percorsi, gare, il tempo di poligono (la statistica guarda il contesto della sessione, che oggi non lo dice), cambio di profilo senza riavviare, avanzamento degli achievements in unità leggibili (oggi secondi e metri grezzi), schermate di caricamento.

### M2 — Profilo del giocatore

- **Scelta, creazione, rinomina, copia e cancellazione** di più profili sullo stesso computer; un profilo attivo per volta.
- Alla creazione: nome e nominativo radio, emblema, livello d'aiuto di partenza, modo degli stick (1–4), unità di misura.
- Ogni profilo ha i suoi **salvataggi** (mondo, missioni, danni), le sue **impostazioni**, le sue **statistiche** e i suoi **achievements**, grado e titoli ([02](02_statistiche_e_achievements.md) §4). La persistenza per profilo con copie di sicurezza esiste già nel motore `stats/`: va estesa ai salvataggi del mondo, che oggi stanno in una cartella sola.
- Esportazione e importazione di un profilo (una cartella), per passarlo a un altro computer.

**Primo passo fatto il 2026-12-04** (`UMelProfileSubsystem`): ogni profilo è una cartella in `Saved/Profili/<nome>` con la scheda (`profilo.json`: nominativo, emblema, modo degli stick, unità, aiuti, date), la carriera e i salvataggi del mondo, che non stanno più in `Saved/Mondo`. Operazioni: elenco, crea, copia, rinomina, **cestina** (sposta in `Saved/Profili/_cestino` con data e ora: non cancella), scegli per le prossime partite (`attivo.txt`). Il profilo in uso non si rinomina né si cestina. Nomi da 1 a 24 caratteri fra lettere, cifre, spazio e trattino. Finché non c'è il menu si usano da riga di comando: `-MelProfilo=`, `-MelProfiloCrea=`, `-MelProfiloCopia=da:a`, `-MelProfiloRinomina=da:a`, `-MelProfiloCestina=`, `-MelProfiloScegli=`, `-MelProfiloElenca`. Provato in gioco: crea, copia, rinomina, cestina, nome non valido rifiutato, profilo in uso protetto, mondo salvato e ripreso dalla cartella del profilo, profilo scelto ricordato. **Non provato**: il passaggio dei vecchi salvataggi da `Saved/Mondo` al primo profilo (non ce n'erano). **Mancano**: la schermata, l'uso di modo degli stick, unità e aiuti letti dalla scheda (oggi sono solo scritti), le impostazioni per profilo, esportazione e importazione.

### M3 — Impostazioni avanzate

Per profilo, con valori predefiniti e ripristino per sezione.

- **Comandi**: periferica, mappatura di assi e pulsanti, modo degli stick, zone morte, curve (rate, expo), inversioni, taratura guidata, procedura di armamento; profili per periferica. Il nucleo `input/` li ha già quasi tutti: manca la schermata.
- **Volo e aiuti**: modalità predefinita, aiuti attivi (con l'effetto dichiarato su achievements e archivio «assistito», [02](02_statistiche_e_achievements.md) §7), limite d'angolo, quota di sicurezza.
- **Video e grafica**: risoluzione, finestra o schermo intero, sincronia verticale, limite dei fotogrammi, qualità (ombre, vegetazione, distanza di vista, effetti, particelle), campo visivo, video analogico o digitale nel visore, intensità dei disturbi del video.
- **Audio**: volume generale e per gruppo (drone, ambiente, scoppi, avvisi), ascolto a bordo o realistico, periferica d'uscita.
- **OSD e stazione di terra**: disposizioni, profili, unità, lingua delle sigle (collegato alla fase H4 di [05](05_hud_e_stazione_di_terra.md)).
- **Accessibilità**: grandezza dei testi, contrasto, alternative ai colori per gli stati (bianco, giallo, rosso), riduzione della scossa della telecamera e dei lampi.

**Primo passo fatto il 2026-12-04**: `impostazioni.json` nella cartella del profilo e schermata «Impostazioni» nel menu (su e giù la voce, sinistra e destra il valore). Dodici voci, tutte collegate al gioco: **audio** (volume, ascolto a bordo o realistico), **comandi** (modo degli stick 1–4, zona morta, expo: i comandi si rifanno solo da disarmati), **video** (campo visivo della telecamera, scossa agli scoppi), **grafica** (qualità, scala della risoluzione, sincronia verticale, limite dei fotogrammi, finestra o schermo intero: si applica uscendo dalla schermata). Le opzioni da riga di comando vincono sul profilo; nelle prove le impostazioni valgono ma non si salvano e la grafica non viene toccata. Provato: schermata in immagine (`design/mappa/w22_menu_impostazioni.png`); volume e modo degli stick cambiati con `-MelImposta=voce:valore` restano alla partita successiva. **Non provato**: il cambio dei valori dalla schermata con tasti e pad, l'effetto vero delle voci di grafica, il modo degli stick diverso dal 2 in volo. Aggiunti lo stesso giorno: **volumi per gruppo** (drone, ambiente, scoppi e crolli, avvisi; il sintetizzatore li applica prima del limitatore, test `audio_volumi_per_gruppo`), **lampi degli scoppi attenuati** (il bagliore a un ottavo, per chi è sensibile ai lampi), **ripristino dei valori predefiniti** (Canc due volte; il modo degli stick resta). Poi la **grandezza dei testi** di menu e avvisi (100–150 %; l'OSD del visore resta com'è). Le voci sono diciotto. Misurato di notte: con i lampi attenuati (luce dello scoppio a un ottavo, palla di fuoco e lampo a un ottavo dell'emissione) i pixel quasi bianchi passano dal 5,6 % al 2,0 % dello schermo e la luminosità media da 60 a 42 su 255; la palla di fuoco resta chiara ma meno estesa. Testi al 150 % visti nella schermata degli achievements. **Mancano**: mappatura di assi e pulsanti, taratura, video analogico o digitale, OSD, contrasto e alternative ai colori, testi grandi anche in briefing, debriefing e stazione di terra.

**Regolazione del pad (2026-12-04, dopo la prima prova di volo a mano dell'utente)**: con i ratei da radiocomando del drone di base (imbardata 500°/s, 200°/s già vicino al centro) un tocco della levetta dava un quarto di giro. Il profilo dei comandi prevedeva dei ratei «gamepad» che però nessuno applicava. Ora c'è la schermata «Regolazione del pad» (da Impostazioni): un **preset** (dolce, normale, sportivo; «personale» appena si cambia un valore a mano) e nove regolazioni: imbardata e rollio/beccheggio a fondo corsa, finezza vicino al centro, curva dei ratei, inclinazione massima da stabilizzato, zona morta, curva delle levette, smorzamento, curva del gas. La schermata dice che cosa vogliono dire in pratica (gradi al secondo d'imbardata a un quarto, a metà e a fondo corsa). Predefinito «normale»: 18°/s a un quarto di levetta, 49 a metà, 220 a fondo corsa. I piloti automatici delle prove tengono i ratei di base. Provata con i tasti simulati (`design/mappa/w26_regolazione_del_pad.png`); **la sensazione con il pad vero la deve giudicare l'utente**, e i valori dei preset sono una prima taratura.

**Dopo la perdita del drone (2026-12-05, dalla prova a mano dell'utente)**: a drone distrutto il gioco non diceva nulla e dalla pausa si poteva solo uscire dal gioco. Ora, due secondi dopo la perdita, un riquadro al centro dice che cosa è successo («drone distrutto», «impiegato sul bersaglio», «perso: fibra rotta») e, per lo schianto, perché non c'è stato scoppio (nessuna carica a bordo, oppure carica non innescata, con i tasti per montarla e armarla); **Invio o A** ricarica il livello con un drone nuovo nella stessa sessione, **Esc o Start** apre il menu. Nel menu di pausa due voci nuove: «Nuovo drone (riparti dal punto di partenza)» e «Menu principale». Provato con i tasti simulati: riquadro dopo la rottura della fibra e drone nuovo con Invio (`design/mappa/w27_drone_perso.png`), le due voci della pausa. Nota: lo schianto senza carica che non esplode è voluto (un drone senza carica è solo un drone che si rompe); mancava la spiegazione in gioco.

**Guida pensata per il pad (2026-12-05, seconda prova a mano dell'utente)**: i comandi restavano «nervosi» e il drone non stava fermo da solo, soprattutto con la telecamera inferiore. Cause: con il pad si partiva in ANGOLO, che non tiene né quota né posizione; la modalità con tenuta di posizione c'era nel simulatore ma non nel giro delle modalità; la telecamera inferiore era fissa al telaio e oscillava a ogni correzione; il carico le stava davanti. Ora: (1) si parte in **POSIZIONE** (giro: POSIZIONE, QUOTA, ANGOLO, ACRO): la levetta destra comanda la velocità sul terreno, al centro il drone frena e resta dov'è, a quella quota; senza posizione satellitare ripiega su QUOTA, come prima; (2) preset del pad ritarati più dolci («normale»: imbardata 8°/s a un quarto di levetta, 23 a metà, 150 a fondo corsa; inclinazione 30°; 9 m/s in POSIZIONE; smorzamento 60 ms) e voce nuova «Velocità massima in POSIZIONE»; un profilo con un preset salvato prende da solo la taratura nuova; (3) telecamera inferiore **stabilizzata**, sempre a piombo con la prua in alto, e spostata al livello della punta del carico, che non entra più nell'immagine. Provato da tastiera con i tasti simulati: decollo, due secondi di lato, poi 16 s fermo da solo col vento («Tempo in stazionario 16 s», 20 m di distanza massima). **Non provato**: il pad vero, e la visuale inferiore con il carico montato (in quella prova il carico non risulta montato; che resti fuori dall'immagine viene dalla geometria).

### M4 — Opzioni e regolazioni di gioco

Per campagna, fissate alla creazione o cambiabili dove ha senso.

- **Realismo**: danni del drone, consumo ed effetto del freddo sulla batteria, vento e turbolenza, guasti, disturbi radio, perdita del collegamento, sicura di distanza della carica d'urto.
- **Mondo**: seme, stagione e data d'inizio, scala del tempo, intensità del fronte e della logistica, densità di civili e traffico, attività della difesa aerea.
- **Regole**: severità delle regole d'ingaggio, durata e numero dei compiti, risorse del reparto (droni, batterie, carichi), salvataggio libero o solo alla base.
- **Preset**: addestramento, normale, realistico, personalizzato. Il preset scelto decide se la campagna conta per la carriera o per l'archivio «assistito».

**Primo passo fatto il 2026-12-04**: voce «Nuova campagna» nel menu principale e `campagna.json` nella cartella del profilo. Regolazioni, fissate all'inizio: **preset** (addestramento, normale, realistico; toccando una voce diventa personalizzato), **seme del mondo**, **scala del tempo** (×1, 2, 5, 10, 30), **danni del drone** (senza è un aiuto: la sortita va nell'archivio assistito e la schermata dice che la campagna non conta per la carriera), **sicura di distanza** della carica d'urto, **regole d'ingaggio** leggere, normali o severe (penalità dimezzate, intere, doppie). Cominciando una campagna quella in corso viene **messa da parte** in `campagne_precedenti/<data>` (non cancellata) e il livello si ricarica con il mondo nuovo. Provato da riga di comando (`-MelNuovaCampagna=preset:seme`): mondo nuovo con il seme scelto, ripresa alla partita dopo, seconda campagna con la prima messa da parte, penalità −100 invece di −200 con le regole leggere; schermata vista in immagine (`design/mappa/w22_menu_campagna.png`). **Non provato**: l'avvio dalla schermata con il ricaricamento del livello, la scala del tempo diversa da 1, il drone senza danni in volo, la sicura tolta in gioco (solo nel nucleo). **Mancano**: consumo ed effetto del freddo, vento, guasti, disturbi radio, data e stagione d'inizio, intensità del fronte, densità del traffico, risorse del reparto, salvataggio solo alla base, volo libero e addestramento come modi a sé, ripresa di una campagna messa da parte.

### M5 — Statistiche avanzate, globali e di giocatore

Il catalogo e il motore ci sono ([02](02_statistiche_e_achievements.md)); manca il resto.

- **Collegamento al gioco**: bus degli eventi e `UMelStatsSubsystem`. Volo, energia, radio, ingaggi, attacchi, missioni e mondo pubblicano eventi; le regole `regole_eventi.csv` li portano nelle 112 statistiche. Oggi i conteggi di missione sono fatti a mano nel pilota: passano di qui.
- **Di giocatore**: sortita, missione, campagna, carriera; per drone, allestimento, modalità, stagione, località, tipo di bersaglio; record personali con data e condizioni.
- **Globali**: su tutti i profili del computer e sullo stato del mondo (convogli, fronte, perdite delle fazioni, bersagli per tipo), con il confronto fra profili.
- **Schermate**: riepilogo, tabelle filtrabili, grafici nel tempo, carta delle sortite e dei colpi (quella del debriefing, estesa alla carriera), confronto fra due periodi o due profili.
- **Esportazione** CSV e JSON (già nel motore).
- Statistiche nuove da aggiungere al catalogo per ciò che è nato dopo: attacchi con la carica d'urto (droni impiegati, mancati inneschi per causa, velocità e angolo d'arrivo), campate e strutture, relitti, convogli fermati.

**Fatto il 2026-12-04**: collegamento al gioco, schermata delle statistiche di carriera, schermata delle **statistiche globali** (campagna in corso e confronto fra profili), statistiche nuove per attacco, strutture, convogli e incendi. C'è anche il **riepilogo dell'ultima sortita** (voce del menu di pausa, con gli sblocchi). La schermata delle statistiche cambia **ambito** con Tab o Y (carriera, campagna in corso, sessione, missione, sortita) ed **esporta** la carriera con E (`carriera.csv` e `carriera.json` nella cartella del profilo, con le ripartizioni per drone, modalità, luce, meteo…). L'ambito di campagna riparte con una campagna nuova. Provati: la schermata sull'ambito di sessione e l'esportazione da riga di comando (`-MelEsporta`); non i tasti. Poi le **ripartizioni a schermo**: su e giù muovono un cursore sulle statistiche e a destra compare la ripartizione di quella scelta per ogni sua dimensione (drone, modalità, mappa, meteo, luce, comando, collegamento…), con il **primato** e la sua data per le statistiche di massimo e minimo in carriera (`StatsEngine::breakdown`, test `motore_ripartizione_per_dimensione`; vista dopo un volo notturno, `design/mappa/w22_menu_statistiche.png`; la riga del primato non è stata vista). **Mancano**: ripartizioni per drone, stagione e località, record con data, grafici nel tempo, carta dei colpi di carriera, esportazione dal menu.

### M6 — Achievements

- **Collegamento al gioco**: `UMelAchievementsSubsystem` sui 475 achievements del catalogo, con serie, livelli, punti, rarità, prerequisiti, gradi e titoli.
- **Notifiche** in volo, discrete (fuori dalla finzione, [05](05_hud_e_stazione_di_terra.md) §2), e riepilogo a fine sortita e nel debriefing.
- **Schermata**: per categoria e serie, avanzamento con il valore attuale e quello richiesto, achievements nascosti, filtri (vicini, recenti, rari), ricompense estetiche e titoli del profilo.
- **Ampliamento del catalogo** per i sistemi nuovi (attacco in prima persona, strutture a pezzi, conseguenze sui convogli, missioni), tenendo le regole di [02](02_statistiche_e_achievements.md): niente achievement che premi una violazione delle regole d'ingaggio; con gli aiuti attivi quelli di sortita e missione restano bloccati.
- Validazione del catalogo a ogni build (`valida.py`) e test con sequenze di eventi registrate.

### Ordine proposto e dipendenze

1. **M5 e M6, collegamento** — *primo passo fatto il 2026-12-04*: un sottosistema solo (`UMelStatsSubsystem`) con profilo, eventi di volo, ingaggio, attacco e missione, avvisi degli sblocchi. Restano: gli altri 33 eventi del catalogo, gli aiuti, e togliere i conteggi di missione fatti a mano nel pilota.
2. **M2, profili** — *primo passo fatto il 2026-12-04* (cartelle, scheda, operazioni, salvataggi sotto il profilo). Resta la schermata, con il menu.
3. **M1, menu** — *primo passo fatto il 2026-12-04*: principale, pausa, profili, statistiche, achievements. Da provare a mano.
4. **M3**, impostazioni — *primo passo fatto il 2026-12-04* (dodici voci). **M4**, regolazioni di gioco — *primo passo fatto il 2026-12-04* (sei regolazioni e la voce «Nuova campagna»).
5. **M5 e M6, schermate** e ampliamento del catalogo.

L'interfaccia va fatta in Unreal (UMG o Slate): non è parallelizzabile con altro lavoro in Unreal. Il collegamento del punto 1 e l'ampliamento del catalogo sì.

### Prove dei menu con i tasti simulati (2026-12-04)

`-MelTasti=<elenco>` preme da sola una sequenza di tasti (nomi di Unreal separati da virgole, uno ogni 0,35 s; `Wait` aspetta, `Foto` scrive un'immagine numerata) e il registro dice a ogni tasto in quale schermata e su quale voce si è. Con questa opzione sono stati percorsi, su un profilo di prova poi cancellato:

1. menu principale → profili → nuovo profilo scritto da tastiera → impostazioni → due valori cambiati e salvati → «Esci»;
2. volo libero con ora, carico e percorso a porte → «Decolla» (ricaricamento) → pausa con Esc → ultima sortita → ripresa → pausa e ripresa con Start → «Salva ed esci»;
3. nuova campagna con preset diverso → conferma (ricaricamento) → pausa → statistiche → cambio d'ambito con Tab → esportazione con E;
4. profili: copia, rinomina, cestina (due volte Canc), scelta per la prossima partita.

**Due difetti veri trovati e corretti**: con **Esc** il menu di pausa si apriva e si richiudeva nello stesso fotogramma (lo stesso tasto valeva subito come «indietro»; con Start funzionava); avviando una **nuova campagna dal menu** il livello ricaricato riprendeva il mondo vecchio, perché all'uscita dal livello il gioco lo risalvava sopra quello nuovo (ora la campagna in corso viene salvata, messa da parte, e non più risalvata).

Poi, con i tasti **tenuti premuti** (`Tasto*secondi`):

5. i menu con i tasti del pad: croce, A, B, LB e RB, Y per l'ambito, ripristino dei predefiniti con Canc due volte;
6. un **volo vero da tastiera**, senza traiettoria imposta: gas in basso (S) e grilletto (barra) tenuti, «comandi del pilota: armato», gas in alto, decollo e salita a 131 m, «Contatto» e «Primo volo» sbloccati, pausa, ultima sortita.

Nel registro, durante le attese, c'è scritto se il gioco vede davvero premuto ogni tasto tenuto. Il cambio di carico con L vale solo con la stazione di terra aperta (come dice il manuale): a stazione chiusa non fa nulla, ed è giusto così.

7. tre **voli con la carica d'urto** da tastiera: mancato innesco per la sicura di distanza, mancato innesco in una caduta verticale, attacco in picchiata oltre i 150 m. Da qui è emerso un **terzo difetto vero**: l'innesco giudicava «di muso» rispetto all'asse del telaio invece che a quello della telecamera, e in volo veloce negava anche un arrivo dritto (design/16).

8. la **stazione di terra** con M, il giro dei tre allestimenti con L (nessun carico, da sgancio, carica d'urto) e il briefing con J;
9. uno **sgancio** da tastiera: carico montato dalla stazione, armamento, spoletta, salita, sgancio a 31 m dal suolo, caduta in 2,8 s e giudizio delle regole d'ingaggio. Il carico è caduto a una ventina di metri dal bersaglio: la sequenza di tasti non corregge la rotta. (Al primo tentativo avevo messo il bersaglio nello stesso punto del drone, che è partito dentro l'autocarro e si è rovesciato: errore della prova, non del gioco.)

10. un **attacco mirato volato dai soli comandi** (`-MelAttaccoGuidato`): un pilota di prova tiene il bersaglio sulla traiettoria con imbardata, beccheggio e gas, e colpisce un autocarro a 260 m, e poi una casa, che perde una campata di tetto (design/16).

11. lo stesso pilota contro un **convoglio in marcia**: mancato. La guida è troppo semplice per un bersaglio che si muove di traverso (design/16).

12. lo stesso pilota **dopo il rilascio dal drone madre**: 6,5 km di trasferimento, picchiata da 266 m, innesco a sei metri dal punto di mira (design/16).

Resta non provato **con le mani**: un pad fisico (gli assi delle levette non sono simulati), la sensazione dei tempi (tocco breve di Start), la leggibilità a schermo, e un colpo a segno ottenuto da una persona (il pilota di prova mira e colpisce, ma non è una persona: non ha ritardi e non guarda il video).

### Passaggi di sessione (rilettura del 2026-12-04)

Nuova campagna, volo libero e ritorno alla campagna ricaricano il livello nello stesso processo. Corretto dopo una rilettura: la **sortita** in corso si chiude quando il pilota lascia il livello (prima restava aperta e la successiva non cominciava), la **missione** in corso per le statistiche si chiude con il livello, l'ambito «campagna» delle statistiche riparte con una campagna nuova. Provato: un ricaricamento a metà sortita dà due sortite distinte. La memoria del mondo precedente viene liberata: i distruttori del sottosistema del mondo e del pilota cancellano già mondo, zona vicina, missioni, danni, radio, drone e comandi quando il motore raccoglie il livello vecchio (una nota precedente che parlava di una perdita di memoria era sbagliata: non avevo guardato i distruttori).

### Il costo della zona vicina (2026-12-04)

`near_esempio_e_costo` (`world/tests/test_near.cpp`) misura il costo medio di un aggiornamento della zona vicina e chiede meno di 200 µs. Era fallito una volta su sette, a macchina carica (228 µs contro i 149–152 soliti). Misurando i commit precedenti, compilati allo stesso modo: 3 µs alla nascita della zona vicina, 86 µs con le formazioni, 88 µs con le colonne sulle strade, 120 µs con la marcia credibile e le figure a piedi.

La causa era uno spreco: a ogni aggiornamento venivano preparate tutte le 55 formazioni della mappa, compreso il calcolo del lato della linea, e solo dopo si scartava ciò che era lontano. Ora le formazioni fuori portata si scartano subito (in linea: oltre mezzo settore più 5,2 km più il raggio seguito; in riserva: oltre 1,5 km più il raggio). **Costo attuale: 74 µs**, con lo stesso numero di entità in vista (69,7 in media, 286 al massimo) e tutti i test verdi. Il limite di 200 µs resta: ora il margine è largo.

### Fotogrammi al secondo (controllo del 2026-12-04)

Con `-MelFps`, a 1920×1080 in finestra su questa macchina, dopo le aggiunte della giornata: 57–60 fotogrammi al secondo (16,6–17,5 ms, peggiore 21–24 ms) vicino a una formazione in linea, sopra una città con un condominio a pezzi e le macerie, e accanto a un mezzo in fiamme con le particelle. Il gioco gira al limite della sincronia verticale in tutte e tre. L'unico fotogramma lungo (400 ms) è quello in cui la prova scrive l'immagine su disco. Non misurato: una partita lunga con molti relitti ed edifici colpiti, la notte, la pioggia.

### Decisioni da prendere

- Quanti profili e se proteggerli (nessuna protezione è la proposta: è un gioco locale).
- Elenco e valori dei preset di realismo, e quali opzioni escludono dalla carriera.
- UMG o Slate per le schermate; stile grafico del menu (coerente con la stazione di terra o distinto).
- Nomi italiani definitivi per «achievements» nell'interfaccia (oggi il termine è inglese nei documenti).
