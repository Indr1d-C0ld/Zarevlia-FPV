# Zarevlia FPV — Fronte e insediamenti di Zarevlia

Stato: **approvato** (fronte lungo il fiume con la piega verso est, Kostenhorod contesa, località fuori mappa come riferimenti) · 2026-11-26

Collocare sulla mappa di 32 × 32 km, ormai costruita (W2), la linea del fronte, le retrovie delle due parti, le località già approvate in [`design/01`](01_fazioni_e_nomenclatura.md), le strade, la ferrovia e i ponti. Da qui partono le fasi successive: strade e villaggi in Unreal (W2), fazioni e regia del fronte (W4).

![Carta del fronte e degli insediamenti](mappa/fronte.png)

La carta si rigenera da [`mappa/fronte.json`](mappa/fronte.json) con `python3 design/tools/mappa_fronte.py`: per spostare una località o la linea basta modificare il file. Coordinate in km, x verso est e y verso nord.

## 1. Il terreno, in breve

- **Severlyna**, il grande fiume: scende da nord a x ≈ 22 km, piega a (23, 20) e corre verso sud-ovest fino al bordo sud.
- **Riva ovest bassa**: una piana alluvionale larga fino a 8 km, a 10–20 m, piatta e aperta; poi l'altopiano della steppa a 50–90 m, con il fiume minore che entra da ovest e un fitto reticolo di forre a sud-ovest.
- **Riva est alta**: altopiano a 100–157 m, molto boscoso. È la "riva alta da un lato e bassa dall'altro" già prevista in `design/01`.
- **Rilievo minerario** (cumuli e scavi) a sud-est, attorno a (27, 6).
- I siti dei villaggi coincidono con i vecchi abitati che il dato di copertura lascia ancora intuire (orti, alberi, appezzamenti piccoli): i nostri villaggi si appoggiano a quel disegno.

## 2. Il fronte

| Elemento | Proposta | Perché |
|---|---|---|
| **Linea di contatto** | Lungo la Severlyna da nord fino a Ryzhanyne (y ≈ 12,5 km), poi verso est attraverso l'altopiano e il bacino minerario fino al bordo est (y ≈ 9–10 km) | Il fiume è il confine naturale di un fronte congelato; la piega mette nella fascia del fronte anche cumuli di scorie, città-fabbrica e villaggi, come chiede `design/06` |
| **Fascia del fronte** | ±4 km dalla linea: 8 km in tutto | Dentro i 6–10 km previsti; copre la piana aperta, il fiume e il bordo della riva alta |
| **Unione** (giocatore) | Riva est a nord della piega: l'altopiano alto e boscoso | Posizioni dominanti e coperte per la stazione mobile, coerente con un esercito di massa con molta artiglieria e guerra elettronica |
| **Kestria** | Tutto l'ovest, più una **testa di ponte** sulla riva est a sud della piega (Kozharets e il bacino minerario), rifornita da un ponte intatto nelle retrovie | Difesa in profondità sulla piana e sulle forre; la testa di ponte crea un secondo settore, terrestre, oltre a quello fluviale |
| **Kostenhorod** | Città-fabbrica **contesa**, sulla linea | Combattimento urbano e fra i cumuli; obiettivo permanente per entrambe le regie |

Effetti sul gioco:
- dal bordo della riva alta il fiume e la piana sono a 2–6 km: portata comoda per gli FPV radio, mentre per i bersagli nelle retrovie di Kestria (10–20 km) servono ripetitori, drone madre o fibra, come previsto dalle fasi radio R4 e R5;
- la piana aperta espone i mezzi; filari, forre e villaggi diventano i ripari;
- la stazione del giocatore sta nelle retrovie dell'Unione, a 4–8 km dalla linea: abbastanza vicina per lavorare, abbastanza lontana da non essere sempre sotto tiro (il rischio è già calcolato dalla GCS, fase H2).

## 3. Località sulla mappa

| Località | Parte | Dove (km) | Ruolo |
|---|---|---|---|
| **Lavryshopil**, quartieri nord | Kestria | (4, 1,6), sul bordo sud-ovest | Capoluogo con difesa aerea; il resto della città è fuori mappa a sud |
| **Kostenhorod** | conteso | (27, 7,5) | Città-fabbrica del bacino minerario, sulla linea |
| **Mokrynivka** | Kestria | (30, 3,5) | Villaggio minerario nella testa di ponte |
| **Kozharets** | Kestria | (18,8, 6,8) | Villaggio della testa di ponte, vicino al ponte che la rifornisce |
| **Zhytanivka** | Kestria | (2,2, 12) | Villaggio sulla Kalytytsia |
| **Nyvalivka** | Kestria | (8, 15,4) | Villaggio di foresta-steppa con filari, nodo di strade e ferrovia |
| **Krutylove** | Kestria | (10, 25,5) | Villaggio dell'altopiano nord-ovest |
| **Hlyboryne** | conteso | (16, 17) | Villaggio di pianura con linee di trincee, sul bordo della piana |
| **Zvenyhivtsi** | conteso | (18, 27,5) | Villaggio di confine a nord |
| **Tavolivka** | conteso | (19,5, 22,5) | Villaggio della piana all'imbocco dei ponti di Dovzhanyn |
| **Ryzhanyne** | conteso | (18,3, 12,6) | Villaggio abbandonato sul fiume, dove la linea piega; ponte distrutto |
| **Dovzhanyn** | conteso | (22,7, 20,6) | Nodo fluviale: diga, ponte stradale e ferroviario danneggiati; scenario della fibra ottica e della guerra elettronica |
| **Bervlivka** | Unione | (24, 24) | Villaggio occupato sulla riva alta |
| **Yavalivtsi** | Unione | (21,6, 16,3) | Villaggio occupato sulla riva alta (nome scelto dalla riserva già verificata) |
| **Hesmovo** | Unione | (29,5, 22) | Nodo ferroviario e deposito |
| **Torvinsk** | Unione | (28,5, 28) | Base |
| **Gledninsk** | Unione | (30, 15,5) | Campo droni |
| **Kosogino** | Unione | (26,5, 13,5) | Deposito avanzato, al margine della fascia |
| fiume **Kalytytsia**, forre di **Chervlka** | Kestria | ovest e sud-ovest | Il fiume minore che entra da ovest e il reticolo di forre a sud-ovest |

I villaggi di Kestria occupati dall'Unione tengono il loro nome: il territorio è conteso e rivendicato da entrambe. I nomi dell'Unione restano alle installazioni militari, come in `design/01`.

## 4. Località fuori mappa

Restano nel mondo come riferimenti (direzioni, provenienza della logistica, testi delle missioni), ma non sulla mappa di 32 km:
- **a nord, a monte**: il bacino di **Tavolova**, regolato dalla diga di Dovzhanyn; le pinete di **Hlybavka** e il villaggio di **Pidborivka**;
- **a sud**: il resto di **Lavryshopil**, il porto di **Prystynopil**, la costa e l'isola di **Ostylka**;
- **a est**: le retrovie profonde dell'Unione (**Gorvalovka**, **Zarechgorsk**, **Bratvinsk**) e il poligono di **Merzlinsk**.

## 5. Strade, ferrovia e ponti

- **Strade principali** (asfalto): la dorsale ovest-est da Lavryshopil a Dovzhanyn e Hesmovo; la strada del sud che rifornisce la testa di ponte; la strada centrale per Ryzhanyne, interrotta al fiume; i collegamenti fra i villaggi. Sulla carta sono una bozza a linee rette: il tracciato vero seguirà il terreno (pendenze, guadi, filari).
- **Strade secondarie**: le carrarecce dei campi (già fatte) e sterrati fra villaggi e fattorie.
- **Ferrovia**: una linea d'anteguerra da Lavryshopil a Hesmovo, tagliata dal fronte a Dovzhanyn; due diramazioni verso nord, una per parte.
- **Ponti sulla Severlyna**: Dovzhanyn (diga e ponti danneggiati), Ryzhanyne (distrutto), un ponte intatto nelle retrovie di Kestria a sud-ovest, che rifornisce la testa di ponte e ne fa un bersaglio.

## 6. Realizzazione (dopo l'approvazione)

1. Strade: tracciati generati sul terreno fra i punti della carta (percorso di costo minimo che evita pendenze, acqua e boschi), con un rilevato raccordato al Landscape e uno strato di materiale per l'asfalto.
2. Ferrovia e ponti: rilevato, binari e ponti come forme provvisorie; diga di Dovzhanyn.
3. Villaggi: case basse con orti lungo le strade, chiesa, silos e fattoria collettiva; città con condomini prefabbricati; distrutti in proporzione alla vicinanza al fronte. Prima con forme di base, poi con modelli veri.
4. Lo stato del fronte (linea, parti, località) entra nel nucleo del mondo in W3–W4, da `mappa/fronte.json`.

## Stato

- 2026-11-26: strade principali e secondarie, ferrovia e ponti fatti sulla mappa intera ([`tools/terrain`](../tools/terrain/README.md): `roads.py` e `grading.py`). Rispetto alla bozza: il ponte ferroviario di Dovzhanyn sta 400 m a valle di quello stradale, perpendicolare al fiume (i due tracciati passavano per lo stesso punto e i ponti si incrociavano); la strada del sud e la ferrovia non hanno più punti di passaggio intermedi (facevano anse inutili).

- 2026-11-26: abitati generati (`tools/terrain/villages.py`): ~4600 edifici fra villaggi, le due città e le installazioni, con lo stato che dipende dalla distanza dal fronte; forme di base in attesa dei modelli veri.

## 7. Decisioni (approvate)

1. **Andamento del fronte**: lungo la Severlyna e poi verso est attraverso il bacino minerario, con la testa di ponte di Kestria a sud-est.
2. **Kostenhorod**: contesa, sulla linea di contatto.
3. **Località fuori mappa**: restano come riferimenti (direzioni, logistica, testi delle missioni), come al punto 4.
