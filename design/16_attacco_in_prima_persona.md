# 16 — Attacco in prima persona con la carica d'urto

Stato: **primo passo** al 2026-12-04 (nucleo in `world/src/hit.cpp`, 2 test; gioco in `MelDronePawn.cpp`, `MelHUD.cpp`).

Il drone porta sul bersaglio una carica fissa e finisce con lei. Come tutto il danno (design/13) è una **meccanica di gioco con valori inventati**: non descrive ordigni o spolette veri. Ciò che è curato è la coerenza di volo, geometria, procedura e conseguenze.

## La carica d'urto

- Terzo allestimento del Vespra-7, scelto a terra con **L**: nessun carico → carico da sgancio (0,6 kg) → carica d'urto (0,6 kg). Stessa massa del carico da sgancio, quindi stesso volo (design/03): più peso, più consumo, meno margine di spinta.
- È **fissa**: il comando di sgancio risponde «carica d'urto: fissa, non si sgancia».
- `mel::hit::strikeLoad()`: spinta 140 (il carico leggero 100), raggio d'area 3,0 m (3,5), danno d'area 75 (55), e **agisce al contatto**: l'effetto d'area parte dal punto d'ingresso (15 cm dentro), mentre la spinta prosegue lungo la direzione d'arrivo fino a 3 m oltre ciò che supera. Il carico sganciato invece sfonda e agisce dietro.

## L'innesco frontale (`mel::hit::frontFuze`)

La carica agisce all'urto solo se valgono tutte:

1. **innesco armato** dal pilota (F, o Back + Start: lo stesso comando della spoletta);
2. **sicura di distanza**: almeno 150 m in linea retta dal punto di decollo o di rilascio dal drone madre (si può togliere nelle regolazioni della campagna, piano M4);
3. **velocità d'arrivo** di almeno 8 m/s;
4. arrivo **di muso**: la velocità sta entro 60° dall'**asse della telecamera di volo**, cioè da dove guarda il pilota. (Fino al 2026-12-04 era l'asse del telaio: sbagliato, perché in volo veloce il telaio è inclinato in avanti di una cinquantina di gradi e la telecamera, alzata di 25°, guarda lungo la traiettoria. Con l'asse del telaio anche un arrivo dritto sul bersaglio risultava «non di muso».)

In ogni altro caso l'urto è uno schianto, la carica resta inerte (per sempre, se lo schianto distrugge il drone) e l'avviso dice perché («innesco in sicura», «sicura di distanza», «urto troppo lento», «urto non di muso»). Si giudica con la velocità d'arrivo, non con quella del rimbalzo.

## In gioco

- **Dove agisce**: se il tratto percorso in un fotogramma attraversa l'ingombro di un mezzo o di un apparato (`SegmentHitsTarget`), la carica agisce lì, con la direzione d'arrivo; altrimenti al primo contatto con il suolo o con un ostacolo (edifici compresi), dove vale anche l'effetto d'area sul bersaglio più vicino.
- **Esito**: lo stesso calcolo a parti di design/13 (riquadro a raggi X, effetti, audio, relitti, conseguenze sui convogli), e le stesse **regole d'ingaggio** dello sgancio: zona autorizzata, nessun ingaggio (−200), chi non è un bersaglio (−300).
- **Il drone è impiegato**: distrutto all'urto, non conta fra le perdite della missione; conta fra i carichi impiegati e, se a segno, fra i bersagli colpiti.
- **A schermo**: sotto il mirino lo stato dell'innesco (in sicura; sicura di distanza con i metri che mancano; innesco armato) e ciò che sta sulla traiettoria (distanza, secondi, velocità). Dopo l'urto lo schermo è nero, «collegamento perso all'impatto», con l'esito e l'analisi del colpo.

## Verifica

- Nucleo: `innesco_frontale_della_carica_d_urto` (le quattro condizioni e il limite del cono a 55° e 65°), `carica_d_urto_contro_carico_leggero` (di fianco a 26 m/s il centro dell'effetto è sul punto d'ingresso; il carico leggero prosegue dentro).
- In gioco (`-MelCarica=0.6 -MelBersaglio=autocarro -MelBersaglioAvanti=40 -MelAttaccoDiProva=3`): il drone arriva sull'autocarro a 25,8 m/s, la carica agisce (6 passi, struttura all'86 %), senza ingaggio autorizzato scatta la violazione; con `-MelIngaggio` lontano, «fuori zona». Immagini: `design/mappa/w20_attacco_in_picchiata.png`, `w20_attacco_dopo_l_urto.png`.
- **Voli da tastiera con i tasti simulati** (2026-12-04, senza traiettoria imposta): caduta a 60 m dal decollo con l'innesco armato → «non innescata: sicura di distanza», drone perso; caduta in verticale a gas zero, livellato, oltre i 150 m → «non innescata: urto non di muso» (giusto: guardava l'orizzonte e cadeva in giù); picchiata con il muso in avanti e il gas a metà, a 230 m dal decollo → «innesco armato», traiettoria a 105 m e 7,0 s, e all'urto «carica d'urto innescata a 17,3 m/s» (`design/mappa/w20_attacco_da_tastiera.png`). È da questi voli che è emerso il difetto dell'asse.
- **Attacco guidato dai soli comandi** (`-MelAttaccoGuidato`, 2026-12-04): un pilota di prova muove imbardata, beccheggio e gas come farebbe un pilota, senza imporre nulla allo stato del drone. Crociera in QUOTA con la prua sul bersaglio, poi, quando il bersaglio è 32° sotto l'orizzonte, picchiata in ANGOLO con il muso giù e il gas che regola la pendenza. Da 60 m di quota su un autocarro a 260 m: picchiata da 98 m, bersaglio tenuto sulla traiettoria fino a 3 m, **colpo a segno** («colpo su AUTOCARRO: danneggiato, struttura all'86 %», carica innescata a 14,4 m/s; `design/mappa/w20_attacco_guidato.png`). È la prima prova di un attacco mirato con la dinamica vera del volo. Con un punto di mira a scelta (`-MelGuidaX`, `-MelGuidaY`, `-MelGuidaAlt`) lo stesso pilota ha colpito **una casa** a 260 m: la carica si innesca al contatto con l'edificio, a 14,5 m/s, e la casa perde «tetto, falda sud, campata 1» (struttura al 95 %). Non è un pilota umano: non sbaglia, non ha ritardi, non guarda il video.
- **Dopo il rilascio dal drone madre** (2026-12-04): rilasciato dall'Albatra-M a 6,5 km dal punto di mira, il pilota di prova li percorre a 33 m/s, rallenta nell'ultimo chilometro e mezzo, entra in picchiata da 266 m di quota a 9 m/s e la carica si innesca all'urto con il suolo a 16,6 m/s, a sei metri dal punto. La sicura di distanza si misura dal punto di rilascio. Al primo tentativo, entrando in picchiata a 32 m/s, il drone era arrivato troppo ripido: urto a 21,5 m/s «non di muso», **drone distrutto e carica inerte** (la regola dei rimbalzi, vista in azione). Mirato al suolo, non a un bersaglio: con il drone madre il bersaglio di prova viene posato sotto la madre e non dove serviva.
- **Bersaglio in movimento: non riuscito** (`-MelGuidaConvoglio`, 2026-12-04). Il pilota di prova insegue il mezzo di convoglio più vicino con un anticipo sulla sua velocità. Contro una colonna a circa 40 km/h, partendo a 250 m e 60 m di quota, ha picchiato da 92 m e ha **mancato**: il mezzo non era più sul punto previsto e il drone è finito a terra. La guida è troppo semplice (corregge solo con l'imbardata, stima la velocità del bersaglio alla buona, picchia a 15–20 m/s contro un bersaglio che ne fa 11 di traverso). Dice qualcosa di vero sul gioco, cioè che un mezzo in marcia è un bersaglio difficile, ma non dimostra che sia colpibile: resta da provare, con una guida migliore o con una persona. In quel volo il drone ha strisciato sul terreno: due contatti «non di muso» senza innesco, poi un terzo contatto con l'innesco. Ogni contatto è giudicato a sé. Riguardato lo stesso giorno: in quei contatti il drone **non era distrutto**, strisciava sul terreno perdendo velocità (15, 10, 8, 5 m/s in un volo ripetuto, senza alcun innesco), quindi il giudizio contatto per contatto è coerente. Aggiunta comunque la regola per il caso opposto: se uno schianto senza innesco **distrugge** il drone, la carica resta inerte e i rimbalzi successivi non contano.
- **La prova con `-MelAttaccoDiProva` impone la traiettoria** (il pilota automatico rimetterebbe il drone in volo livellato): **non è una picchiata volata**. Non verificati: l'attacco con un pad fisico e una persona ai comandi, un colpo a segno su un bersaglio in movimento.

## Da fare

- Compiti pensati per l'attacco (oggi vale l'ingaggio di un punto designato). Dal 2026-12-04 il **briefing consiglia l'allestimento**: carica d'urto quando l'ingaggio è l'unico obiettivo della missione (il drone non deve tornare e l'attacco diretto è il più preciso), carico da sgancio quando c'è un altro obiettivo da compiere dopo; con la carica d'urto l'esecuzione ricorda innesco, sicura di distanza e arrivo di muso. Test `missioni_briefing_per_esteso`; visto in gioco il caso con due obiettivi. La voce «droni impiegati in attacco» nel debriefing c'è dal 2026-12-04.
- Perdita progressiva del video in picchiata vicino al suolo (il modello radio c'è già: va guardato in questa fase).
- Scelta della munizione vagante come profilo a sé (attesa in quota sopra la zona, poi attacco).
