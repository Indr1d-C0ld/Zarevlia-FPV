# 14. Missioni: generazione, briefing, debriefing

Stato: **primo passo completato** il 2026-12-04 (nucleo in `world/src/missions.cpp`, 7 test; schermate in gioco).

## Che cos'è una missione

Un ordine del comando al reparto droni: **uno o due obiettivi nello stesso settore**, scelti fra i sei tipi di compito di [design/09](09_fazioni_regia_fronte.md) (ricognizione, sorveglianza, scorta, ricerca di un disturbatore, osservazione, ingaggio), più ciò che serve per prepararla e per giudicarla. I compiti singoli restano: la missione li raggruppa e aggiunge un premio se riescono tutti.

| Modello | Obiettivi |
|---|---|
| Ricognizione e ingaggio | ricognizione, poi ingaggio nello stesso settore |
| Osservazione e ingaggio | osservazione per l'artiglieria, poi ingaggio |
| Caccia al disturbatore | ricerca dell'emittente, sorveglianza dell'incrocio vicino |
| Sorveglianza e ricognizione | sorveglianza di un incrocio, ricognizione |
| Scorta al convoglio | scorta |
| Ingaggio di un punto designato | ingaggio |
| Ricognizione | ricognizione |

Il generatore sceglie un modello con pesi diversi, chiede al mondo il primo obiettivo dove la situazione lo fa nascere e il secondo **nel settore più vicino al primo**. Se il mondo non ha un candidato (notte, nebbia, nessun convoglio) passa al modello successivo. Ogni missione ha un nome in codice di due parole, tratto dalla natura della foresta-steppa. Dopo una missione conclusa il comando ne propone un'altra dopo dieci minuti di mondo.

## Briefing

Otto paragrafi, ricalcolati dallo stato del mondo:

| Paragrafo | Contenuto |
|---|---|
| Situazione | settore, chi preme, come si muove la linea, profondità della zona, convogli avversari |
| Missione | l'ordine e gli obiettivi numerati, ciascuno con ciò che chiede e il suo premio |
| Esecuzione | distanza e rotta dalla base, minuti di avvicinamento, lavoro sulla zona contro l'autonomia utile, quota consigliata, ordine degli obiettivi |
| Minacce | disturbo attivo per banda e distanza, goniometri, profondità, vento, visibilità, notte, freddo; ognuna con un livello |
| Meteo e luce | data e ora, vento con provenienza e raffiche, temperatura, visibilità, nuvole, vento in coda o contro lungo la rotta |
| Collegamenti e allestimento | drone radio o in fibra, ripetitore, carico, ciascuno con il suo perché. È un consiglio: decide il pilota |
| Regole d'ingaggio | zona autorizzata, ciò che non si colpisce mai, abitati entro 1,5 km |
| Tempi e premi | scadenza, punti degli obiettivi, premio di missione |

Allestimento consigliato: fibra con disturbo forte sui collegamenti entro 4 km o con più goniometri; drone madre oltre 9 km dalla base, aerostato fra 5 e 9; carico da 0,6 kg se c'è un ingaggio.

In gioco: `J` apre la schermata, con la carta (base, rotta, obiettivi con la loro zona) e i paragrafi; `I` accetta, `U` rifiuta. La scheda Missione della stazione di terra ne mostra il riepilogo.

## Debriefing

A missione conclusa la schermata si apre da sola (e si riapre con `J`):

- **Esito e giudizio**: insufficiente, mediocre, sufficiente, buono, ottimo. Tutti gli obiettivi senza violazioni né perdite: ottimo. Missione compiuta in parte: sufficiente. Ogni violazione toglie un grado e **con una violazione il giudizio non supera «sufficiente»**; una perdita ne toglie un altro.
- **Carta**: la rotta volata, la base, gli obiettivi (verdi se compiuti, rossi se no), i punti in cui il carico è arrivato.
- **Punti** voce per voce: obiettivi, bersagli colpiti, missione compiuta, violazioni, perdite, totale. Il totale coincide con la variazione del punteggio del reparto.
- **Il volo**: sortite, droni persi, minuti e chilometri volati, quota massima, collegamento minimo, secondi di video degradato e di disturbo, batteria, carichi sganciati e bersagli colpiti. Li raccoglie il gioco mentre la missione è in corso.
- **Analisi**: le ragioni del giudizio e ciò che si può fare meglio (collegamento sceso troppo, disturbo, video degradato, carico andato a vuoto, resa in punti al minuto).
- **Cronologia**: gli eventi dall'accettazione, con il minuto e i punti.

## Verifica

- Nucleo: contenuto della proposta; obiettivi a 1–5 km l'uno dall'altro; missione compiuta con premio e rapporto; parziale, rifiutata, senza posto fra i compiti accettati; varietà (7 titoli e 12 nomi in 12 proposte) e determinismo; debriefing con e senza violazioni; briefing per esteso.
- In gioco: briefing di una missione proposta (`-MelBriefing`), debriefing di una missione di prova (`-MelMissione=ingaggio -MelMissioneProva=12`), con i dati del volo. Immagini `design/mappa/w10_briefing.png` e `w10_debriefing.png`.
- Missione volata per intero in automatico il 2026-12-04 (`-MelMissione=ingaggio -MelCarico=0.6 -MelVolaAlCompito -MelSganciaSulCompito`, partendo a 2 km dal punto): carico a 8 m dal punto, ricognizione completata girando nella zona a 230 m, giudizio «ottimo», +430 punti, 13,8 minuti e 9,6 km di volo; debriefing con la rotta vera in `design/mappa/w12_debriefing_missione_volata.png`.
- **Non verificato**: i tasti `J`, `I`, `U` e i comandi dal pad a mano; un debriefing con violazioni o perdite vere.

## Limiti e cose da fare

- Nel salvataggio entrano la missione proposta o in corso e i contatori (`Saved/Mondo/missioni.sav`, accanto al mondo), non lo storico né i dati del volo raccolti fin lì. Verificato in gioco il 2026-12-04: missione accettata, uscita, riavvio, missione ripresa.
- Al più due obiettivi, perché i compiti accettati insieme sono due.
- Il briefing non conosce i luoghi di culto vicini (stanno nella mappa, non nel nucleo) né le minacce alla quota di volo.
- Catena di missioni (campagna), obiettivi con mezzi da combattimento veri, rientro alla base come parte della missione.

- **Allestimento e carica d'urto** (2026-12-04): `MissionLoadout::strike`. Con il solo ingaggio il comando consiglia la carica d'urto, con un secondo obiettivo il carico da sgancio; il briefing dice quale e perché, e il debriefing conta i droni impiegati in attacco a parte dalle perdite (design/16).
