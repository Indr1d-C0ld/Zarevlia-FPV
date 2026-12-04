# 15. Mezzi da combattimento e posizioni delle formazioni

Stato: **primo passo completato** il 2026-12-04 (modelli, parti, formazioni nella zona vicina).

## Che cosa cambia

Fino a qui i modelli erano solo di trasporto e di apparati radio ([design/10](10_zona_vicina.md) §2: «nessun'arma»). Su richiesta dell'utente del 2026-12-04 il catalogo delle classi di [design/01](01_fazioni_e_nomenclatura.md) §4 comincia a diventare modelli veri: restano mezzi **di fantasia**, senza copie di mezzi reali riconoscibili, e le loro parti restano valori di gioco ([design/13](13_danno_a_parti.md)).

## Modelli (`tools/models/vehicles.py`)

| Modello | Classe | Misure (m) | Segni per riconoscerlo dall'alto |
|---|---|---|---|
| `carro` | carro da combattimento | 9,6 × 3,5 × 3,6 | scafo basso su cingoli, torre grande, canna lunga |
| `vci` | veicolo da combattimento della fanteria | 6,7 × 3,0 × 3,3 | scafo alto a cuneo, torretta piccola |
| `blindato_8x8` | trasporto truppe ruotato | 7,6 × 2,9 × 3,9 | otto ruote, scafo a barca |
| `tattico_4x4` | veicolo tattico leggero | 5,1 × 2,3 × 3,3 | cabina squadrata, pianale telonato |
| `semovente` | obice semovente | 11,2 × 3,3 × 4,3 | grande casamatta arretrata, canna molto lunga |
| `lanciarazzi` | lanciarazzi multiplo | 8,6 × 2,5 × 3,9 | autocarro a sei ruote, fascio di tubi inclinato |
| `difesa_aerea` | difesa aerea | 6,5 × 3,2 × 4,4 | radar a piatto, due contenitori ai lati della torre |
| `obice_trainato` | obice trainato in batteria | 9,9 × 5,0 × 2,3 | canna, scudo, code divaricate, casse |
| `trincea` | posizione campale | 14,2 × 6,1 × 1,2 | parapetti a zig-zag, tratto coperto |
| `ricovero` | ricovero interrato | 6,9 × 5,2 × 4,4 | terrapieno, tetto di tronchi, antenna |

I mezzi hanno la carrozzeria nei colori del lato, un secondo livello di dettaglio sotto gli 80 triangoli e le forme di collisione per il simulatore.

## Parti (`tools/models/parts.py`)

Da 5 a 15 parti per modello, scritte in metri sulle misure del disegno. Il principio, da gioco di carri:

- **carro**: scafo e torre in classe 3, che il carico leggero non supera; cedono il tetto della torre, il cofano del motore e i cingoli (classe 2). Sotto stanno motore, serbatoi e vano di combattimento.
- **vci, blindato, semovente, difesa aerea**: scafo in classe 2; dentro, posto di guida, motore, serbatoio, vano della squadra o riservetta.
- **tattico, lanciarazzi**: lamiera (classe 1), con il motore come unico blocco pieno.
- **posizioni**: parapetti e terrapieni in classe 2; contano il tratto coperto, la postazione, il locale interno, l'ingresso.

Cingoli e ruote hanno ruolo «ruote»: con un cingolo su due fuori uso il mezzo è immobilizzato.

## Formazioni nella zona vicina (`world/src/near.cpp`)

Le formazioni del nucleo del mondo ora si vedono, dal proprio lato della linea:

| Formazione | Dove | Che cosa schiera |
|---|---|---|
| Fanteria in linea | lungo il suo settore | 3 trincee a 350 m dalla linea, 2 ricoveri a 800 m, 3 veicoli da combattimento a 1,3 km (Unione: `vci`; Kestria: `blindato_8x8`), 2 tattici a 1,7 km |
| Appoggio in linea | dietro il settore | 3 pezzi a 3,5 km (Unione: semoventi; Kestria: obici trainati), un quarto pezzo a 4,5 km (Unione: lanciarazzi; Kestria: semovente), una difesa aerea, 2 autocarri |
| In riserva o a riposo | attorno alla sua località | 2 carri, 3 veicoli da combattimento, 2 tattici (appoggio: 2 semoventi, difesa aerea, 2 autocarri) |

Una formazione logorata schiera meno mezzi (in proporzione alla sua forza). Le posizioni dipendono solo dalla formazione, dal settore e dalla linea: restano le stesse fra una visita e l'altra, e si spostano quando la linea si muove.

## Reazioni (2026-12-04)

- **Colonne in marcia.** Una formazione in movimento si vede come colonna fra la partenza e l'arrivo (la sua località e un punto un chilometro dietro la metà del settore), che avanza con il tempo del mondo **lungo le strade** dal proprio lato della linea (percorso della rete, calcolato una volta per viaggio; in linea retta solo sui raccordi fra i campi e la rete, o se la rete non dà un percorso). La formazione ricorda da dove è partita e quando (`from`, `departed`, salvati col mondo). La marcia ha tempi credibili: la colonna resta alla partenza, parcheggiata in fila, per l'80 % del tempo di preparazione (un'ora al massimo, o il 60 % della durata del viaggio), poi percorre la strada a circa 4 m/s, in modo da arrivare all'ora stabilita.
- **Figure a piedi.** Presso ogni trincea e ricovero delle formazioni in linea stanno tre figure, dal lato della formazione, con l'uniforme del lato (mimetico per Kestria, grigio scuro per l'Unione). Sono solo visive: non hanno parti, non sono bersagli e non contano nel punteggio. Di notte non si vedono, e spariscono (al riparo) quando c'è un allarme attivo entro il raggio della formazione più 200 m.
- **Dispersione.** Dopo un colpo su un bersaglio i mezzi delle formazioni entro 700 m lasciano il posto, a turno, a 7 m/s, e si fermano a 180–340 m in direzione opposta al colpo; dopo un quarto d'ora reale tornano. Trincee, ricoveri e pezzi in batteria restano dove sono.
- **Logoramento.** Un mezzo o una posizione di una formazione immobilizzato o fuori servizio le toglie il 3 % della forza, uno neutralizzato il 6 % (evento `formazione.colpita`). Con meno forza la formazione schiera meno mezzi e preme meno nel suo settore.
- **Difesa aerea.** Un mezzo di difesa aerea di Kestria in servizio entro 6 km dal drone madre fa crescere il suo indice di esposizione comunque, anche dal nostro lato, di notte e con poca visibilità: a 2 km o meno il velivolo è perso in cinque minuti. Metterlo fuori servizio toglie la minaccia. La scheda del drone mostra la distanza; il briefing avverte quando una formazione d'appoggio di Kestria è in linea entro 9 km dalla zona.

## Verifica

- Modelli: generati senza errori dai controlli dello script (materiali, base a terra, fari sul muso, triangoli del secondo livello).
- Zona vicina: 45 formazioni in linea e 6 in riserva viste nel mondo di prova, nessun mezzo dal lato sbagliato, posizioni stabili.
- In gioco: tutti i modelli in fila e un carro colpito (`design/mappa/w11_*.png`); un ricovero di una formazione di Kestria trovato dove il registro lo indicava (`w12_formazione_in_linea.png`).
- Reazioni: nel nucleo, dispersione (4 mezzi spostati, 5 posizioni ferme, ritorno), colonna in marcia, logoramento e salvataggio. In gioco, dal registro: dopo un allarme (`-MelAllarme=8`) i mezzi in movimento passano da 0 a 5 e tornano a 0 in meno di un minuto; con una difesa aerea in servizio a 2,7 km l'esposizione del drone madre arriva al 18 % in meno di un minuto (senza: circa il 4 %). Colonna in marcia vista in gioco il primo giorno alle 7 (`-MelOra=7`): le riserve di Kestria vanno in linea, sei mezzi in movimento lungo la strada (`design/mappa/w13_colonna_in_marcia.png`).

## Limiti e cose da fare

- Le colonne sono lente (circa 1 m/s: il tempo di viaggio del nucleo comprende le soste) e tutta la colonna ha la stessa velocità.
- I mezzi stanno nei campi dove li mette la regola, senza cercare strade, filari o abitati.
- I mezzi non sparano e non reagiscono al drone finché non cade un colpo; la difesa aerea minaccia solo il drone madre, non l'FPV.
- Mancano fanteria a piedi, mortai, elicotteri, imbarcazioni e i ponti come bersagli.
