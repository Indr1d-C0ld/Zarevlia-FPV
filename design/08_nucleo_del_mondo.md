# Zarevlia FPV — Nucleo del mondo (fase W3)

Stato: **realizzato** il 2026-12-01 con le scelte consigliate (l'utente ha chiesto di procedere in automatico) · ogni scelta qui sotto resta modificabile. Codice e prove: [`world/`](../world/README.md).

Il nucleo del mondo è la parte del sandbox di [`design/06`](06_mondo_sandbox.md) che vive anche dove il drone non guarda: tempo, stagioni, meteo, villaggi, logistica e salvataggio. È una libreria C++ indipendente da Unreal (`world/`), come il simulatore di volo e le statistiche, provata a tempo accelerato. Fazioni, regia e fronte dinamico sono la fase W4; persone e veicoli visibili nella zona vicina la W5.

## 1. Tempo

| Scelta | Valore |
|---|---|
| Inizio della campagna | **1° giugno, ore 05:30, anno 1** (date senza anno reale: il calendario serve a stagioni e sole) |
| Passo del mondo | fisso di 60 s per la logistica; meteo ogni 10 min; villaggi ogni 15 min |
| Scala del tempo | **1:1 durante le sortite**; a terra ×1, ×10, ×60 o ×360, oppure salto fino a un'ora o all'alba (decisione approvata in `design/06`) |
| Fra le sessioni | il mondo **avanza solo mentre si gioca** (decisione approvata) |
| Ora locale | fuso dell'Europa orientale: il sole culmina alle 12 in inverno e alle 13 con l'ora legale (aprile–ottobre) |

## 2. Sole e stagioni

- **Latitudine 48,5° N**: posizione del sole (elevazione e azimut) con le formule astronomiche standard; alba e tramonto ne discendono (a giugno ~04:45 e ~20:50, a dicembre ~07:45 e ~16:00 ora locale).
- **Stagioni**, le quattro approvate in `design/01`: **estate** (maggio–settembre), **autunno** (ottobre–novembre), **inverno** (dicembre–metà marzo), **fango** (disgelo, metà marzo–aprile). Il fango vero però non dipende dall'etichetta: viene dall'umidità del suolo (pioggia, disgelo, neve che fonde), quindi c'è anche in autunno dopo giorni di pioggia.

## 3. Meteo del clima continentale

Modello stocastico deterministico (seme + tempo), calibrato sulle normali climatiche del clima continentale dell'Europa orientale:

| Mese | G | F | M | A | M | G | L | A | S | O | N | D |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Temperatura media (°C) | −3,8 | −3,2 | 1,9 | 10,0 | 16,4 | 20,2 | 22,4 | 21,5 | 15,7 | 9,0 | 2,6 | −1,6 |
| Precipitazione (mm) | 40 | 37 | 37 | 40 | 47 | 63 | 58 | 41 | 45 | 35 | 41 | 45 |

- **Temperatura**: normale del giorno (interpolata fra i mesi) + escursione diurna (9 °C d'estate, 5 d'inverno, ridotta dalle nuvole) + anomalia lenta (memoria di ~3 giorni, σ ≈ 3,5 °C) + effetto dei fronti.
- **Fronti**: arrivano in media ogni 4 giorni (più spesso d'inverno); un fronte porta calo di pressione, nuvole, precipitazioni, vento più forte che ruota; il fronte freddo abbassa la temperatura.
- **Precipitazioni**: probabilità e intensità legate a fronti e nuvole, scalate per avere i millimetri del mese; neve sotto +0,5 °C.
- **Vento**: dominante da ovest e nord-ovest, medio 3–4,5 m/s (più forte d'inverno e con i fronti), raffiche; diventa il campo di vento del simulatore di volo.
- **Nebbia**: mattine d'autunno e d'inverno umide e senza vento; visibilità da nebbia, pioggia, neve e foschia estiva.
- **Suolo**: un serbatoio d'umidità (pioggia e neve fusa in entrata, evaporazione in uscita) dà l'**indice di fango** 0–1; con il gelo prolungato il suolo indurisce. Il fango rallenta convogli e mezzi fuori strada.

## 4. Villaggi e vita civile

- **Popolazione** dalle case delle località (`tools/terrain/villages.py`): ~3 abitanti per casa intatta, 1 per casa danneggiata, nessuno per le crollate; le città ~60 per condominio.
- **Sfollamento** dalla distanza dal fronte: entro 2 km resta il 5%, fra 2 e 6 km il 30–70%, oltre quasi tutti. Ryzhanyne, abbandonato, è vuoto.
- **Attività** per stagione e ora: semina in aprile–maggio, mietitura del frumento a luglio, raccolta di girasole e mais a settembre–ottobre, aratura in autunno; lavoro nei campi di giorno, mercati in città nei giorni fissi. Il nucleo genera **viaggi civili** sulla rete (auto, trattori, autobus) come pedine con posizione: la zona vicina (W5) li renderà visibili.
- **Osservatori MOI**: pattuglie che si spostano fra i villaggi contesi di giorno (le regole d'ingaggio già previste ne puniscono il danneggiamento).

## 5. Logistica a pedine

- **Rete** dalle strade e dalla ferrovia di `design/07`: un grafo con nodi ogni ~250 m e agli incroci, archi con lunghezza, tipo (principale, secondaria, ferrovia) e ponte. Un ponte distrutto toglie l'arco; uno danneggiato lo rallenta.
- **Depositi e consumatori**:
  - **Unione**: Hesmovo (nodo ferroviario, rifornito dal treno da est), Kosogino (deposito avanzato), Torvinsk (base), Gledninsk (campo droni del reparto Melchior: droni, batterie, ricambi);
  - **Kestria**: Lavryshopil (rifornito da sud), Kozharets (testa di ponte, solo attraverso il ponte sud), Nyvalivka e Krutylove (retrovie).
- **Risorse**: munizioni, carburante, ricambi, batterie, droni; consumo per sito, più alto con l'attività del fronte (W4 lo regolerà).
- **Convogli**: partono quando una scorta scende sotto la soglia; percorso più breve sulla rete con i ponti agibili; velocità per tipo di strada × fango × notte; vicino al fronte (entro 8 km) viaggiano di preferenza di notte. Un convoglio fermato (evento del gioco) perde il carico; la scorta della destinazione scende, e questo pesa sul fronte.
- **Riparazioni**: un ponte nel territorio di una fazione si ripara in alcuni giorni; quelli sulla linea di contatto no (decisione approvata in `design/06`: "un ponte abbattuto resta abbattuto finché la logistica di una fazione non lo ripara").

## 6. Salvataggio

- File di testo a sezioni, con versione e somma di controllo, tre copie di sicurezza e scrittura atomica, come il profilo delle statistiche; separato dal profilo del giocatore (decisione approvata).
- Contiene tempo del mondo, stato del meteo e del generatore casuale, popolazione e sfollati, scorte, convogli in viaggio, stato dei ponti e registro degli eventi.

## 7. Eventi

Il nucleo pubblica eventi (fronte meteorologico, cambio di stagione, convoglio partito, arrivato o perso, ponte riparato, scorta critica): servono alle statistiche, alla futura regia (W4) e ai compiti verso la stazione di terra.

## 8. In Unreal

Il nucleo gira nel gioco: l'ora muove il sole, la luce del cielo si ricalcola, la foschia segue la visibilità e il vento del meteo entra nel simulatore di volo. Nuvole volumetriche, pioggia e neve visibili, mezzi e persone arriveranno con la zona vicina (W5).

## 9. Realizzazione (2026-12-01)

- Libreria `world/`: sei moduli, 42 prove. Un anno di mondo si simula in circa un secondo; una settimana in un decimo.
- Clima verificato su un anno: medie mensili entro ±2,5 °C dalle normali, circa 100 fronti, neve d'inverno (resta possibile qualche nevicata in aprile e ottobre, in media 1,5 giorni l'anno), fango più alto nelle mezze stagioni.
- Popolazione: 36 700 residenti, 21 300 presenti e 15 400 sfollati; fino a ~140 pedine civili di giorno, quasi nessuna di notte; due pattuglie MOI fra le località contese.
- Logistica in equilibrio con i dati di `depositi.csv`: circa un convoglio al giorno per parte ad attività normale, scorte minime attorno al 30%; con il ponte sud abbattuto Kozharets resta senza rifornimenti finché Kestria non lo ripara (~4 giorni).
- In Unreal: sole, luce del cielo, foschia e vento seguono il mondo; la telecamera FPV ha un guadagno automatico per crepuscolo e notte (il progetto ha l'esposizione fissa) e di notte la luce diretta fa da luna. Immagine: [`mappa/w3_ore_del_giorno.png`](mappa/w3_ore_del_giorno.png).

Limiti noti, da riprendere nelle fasi successive:

- le nuvole riducono la luce ma non si vedono; pioggia, neve e manto nevoso non hanno ancora resa visiva (W5);
- pedine civili e convogli esistono nel nucleo ma non sono ancora mezzi visibili (W5);
- la luna è fissa (nessuna fase né orario); la telecamera non ha ancora il rumore del guadagno alto;
- i dati del mondo si leggono dal repository: per il gioco impacchettato vanno copiati in `Content/Mondo`;
- l'attività del fronte che regola i consumi (`setActivity`) è ferma a 1 finché non arriva la regia (W4).
