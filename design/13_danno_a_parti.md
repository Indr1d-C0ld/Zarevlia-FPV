# 13. Danno a parti e analisi del colpo

Stato: **mezzi, apparati e strutture** al 2026-12-03 (nucleo in `world/src/hit.cpp`, 9 test; riquadro di analisi, estetica del danno ed effetti in gioco).

## Impostazione

Il modello è quello dei giochi di carri: ogni bersaglio è diviso in parti, il colpo viene tracciato dentro il bersaglio, per ogni parte si decide se la protezione cede e che cosa succede, e un riquadro mostra il tutto in trasparenza.

Due confini, decisi con l'utente il 2026-12-03:

- **È una meccanica di gioco.** Geometria, ordine delle parti, angolo d'impatto, riparo fra le parti e conseguenze sono coerenti e plausibili. I numeri (soglie di protezione, punti struttura, spinta del carico) sono unità di gioco inventate e tarate sull'esito: non derivano da dati di munizioni o di protezioni reali, e i mezzi sono di fantasia.
- **Solo mezzi, apparati e (più avanti) strutture.** Le persone restano astratte: niente parti, niente riquadro.

## Le parti (`tools/models/parts.py` → `Content/Modelli/parti_mezzi.json`)

Ogni modello di `vehicles.py` ha da 4 a 12 scatole, esterne o interne, con:

| Campo | Valori |
|---|---|
| Ruolo | struttura, abitacolo, motore, trasmissione, ruote, serbatoio, carico, energia, funzione |
| Protezione | 0 telo o vetro, 1 lamiera, 2 struttura robusta, 3 blocco pieno |
| Punti struttura | da 35 (un'antenna) a 260 (il pianale di un autobus) |

Lo stesso file porta il **profilo** del modello: gli spigoli vivi della geometria vera (bordi liberi e pieghe oltre 28°), da 200 a 1000 segmenti, per il disegno a raggi X.

## Il calcolo (`mel::hit::resolve`)

1. **Percorso.** Il colpo è un raggio nel riferimento del bersaglio. Le parti toccate si ordinano per punto d'ingresso.
2. **Protezione e angolo.** La spinta parte da 100 unità, scalata con la velocità d'impatto (da 0,6 a 1,25). Superare una parte richiede 4, 16, 45 o 120 unità secondo la classe, divise per il coseno dell'angolo dalla perpendicolare: di striscio la stessa parete vale di più. Oltre 68° una parte robusta **devia** il colpo.
3. **Superata o fermato.** Se la spinta basta, la parte prende danno pieno e il colpo prosegue con il 62 % di ciò che avanza; altrimenti il colpo si ferma lì con danno ridotto.
4. **Effetto d'area.** Dal punto in cui il colpo si ferma (o tocca terra), entro 3,5 m: danno che cala col quadrato della distanza, ridotto dalla protezione della parte e da ogni altra parte che sta in mezzo (**riparo**).
5. **Conseguenze.** Motore, trasmissione o posto di guida fuori uso, o metà delle ruote: mezzo **immobilizzato**. Tutte le parti di energia o di funzione fuori uso: apparato **fuori servizio**. Serbatoio forato: **incendio** con probabilità 25 % (55 % se distrutto). Incendio, struttura sotto il 35 %, o immobilizzato e fuori servizio insieme: **neutralizzato**.
6. I danni si **accumulano**: un secondo colpo parte dallo stato lasciato dal primo. A parità di seme l'esito è identico.

## In gioco

- **Che cosa colpisce**: il carico sganciato (lungo la caduta, tratto per tratto) e il drone stesso se urta a più di 8 m/s con il carico a bordo e la spoletta armata.
- **Conseguenze**: un mezzo immobilizzato resta dov'è; uno neutralizzato resta dov'è, annerito; un disturbatore o un goniometro fuori servizio smette di disturbare o di ascoltare.
- **Punteggio**: dentro la zona di un ingaggio accettato, oltre al premio del compito: +15 danneggiato, +40 immobilizzato o fuori servizio, +80 neutralizzato. Colpire un mezzo civile, degli osservatori o dell'Unione: −300, ovunque.
- **Telecamera ventrale** (`V` o dorsale destro): guarda in giù, con una croce sulla verticale, per lo sgancio dall'alto. Con la telecamera di volo si colpisce in picchiata.

## Il riquadro di analisi

In basso a destra per una ventina di secondi: assonometria che gira piano attorno al bersaglio con il profilo vero del modello, il reticolo a terra a passo di un metro, le parti come volumi tratteggiati, la traiettoria che avanza e la sfera dell'effetto d'area; a fianco le proiezioni di lato e dall'alto con la scala grafica; sotto, velocità e direzione del colpo e il referto riga per riga, con i richiami numerati sulle parti e la barra di struttura rimasta. Le parti prendono colore (bianco intatta, giallo danneggiata, rosso fuori uso) nell'ordine in cui il colpo le raggiunge.

## Estetica del danno e effetti (2026-12-03)

- **Pezzi.** `parts.py` divide la geometria di ogni modello nei pezzi delle sue parti esterne (ogni triangolo va alla parte più piccola che ne contiene il baricentro) più un «resto»: 81 mesh in `/Game/Modelli/MezziParti`. Un bersaglio colpito smette di essere un'istanza del suo modello e viene disegnato a pezzi.
- **Stato per pezzo.** Danneggiata: carrozzeria, telo e vetri anneriti. Fuori uso: bruciata, e deformata secondo il ruolo: ruota a terra, telo afflosciato, cabina schiacciata, antenna abbattuta, palo piegato, il resto inclinato e sceso di qualche centimetro. Con le ruote fuori uso il mezzo si abbassa. In caso d'incendio tutto il mezzo brucia.
- **Particelle.** Quadrati rivolti alla telecamera con una texture di sbuffo generata da noi (`tools/fx/textures.py`, materiale `M_Particella` con opacità, calore e polvere per istanza), mosse in C++ con gravità, attrito, galleggiamento e vento del mondo. All'impatto: lampo, palla di fuoco che diventa fumo, scintille e schegge in parabola, anello di polvere, bruciatura a terra, bagliore. Dopo: fumo per mezzo minuto; sui mezzi in fiamme, fiamme vive, colonna di fumo e luce che tremola.

Immagine: `design/mappa/w9_estetica_del_danno.png`.

## Effetti di esplosione (2026-12-04)

All'impatto, oltre a lampo, palla di fuoco, scintille, schegge e anello di polvere:

- **Onda d'urto a terra**: due anelli stesi sul terreno (texture `T_Anello`, materiale `M_Anello`) che si allargano fino a 15 m in meno di mezzo secondo e svaniscono.
- **Detriti veri**: 26 cubetti bruciati per colpo, in parabola, che rimbalzano perdendo velocità, rotolano, fanno ombra e restano a terra mezzo minuto.
- **Fumata a fungo**: un nocciolo scuro e caldo che sale più lento della palla di fuoco; il fumo ha sfumature di grigio diverse da sbuffo a sbuffo.
- **Vampata del serbatoio**: quando un mezzo prende fuoco, una fiammata larga e arancione, una volta sola.
- **Braci** che salgono dagli incendi e si spengono, portate dal vento.
- **Crollo**: niente lampo; un polverone basso e largo, macerie che rotolano, un anello lento di polvere.
- **Scossa della telecamera**: uno scoppio entro 150 m dal drone la scuote di qualche grado per mezzo secondo.

- **Di notte** (2026-12-04): le particelle non sono illuminate dal motore, quindi il gioco dice loro quanta luce c'è. Due dati per istanza in più (`M_Particella`, `M_Anello`): la luce dell'ambiente (1 di giorno, 0,03 di notte, meno con le nuvole) e il **riverbero arancione** dei fuochi vicini (incendi entro 14 m, lampo dello scoppio entro 30 m). Di notte il fumo è scuro e si vede solo dove il fuoco lo rischiara; la luce dell'incendio è più arancione e meno forte. Immagine: `design/mappa/w16_incendio_di_notte.png`.

L'audio di scoppi, crolli e incendi è in [design/12](12_audio.md).

## Strutture (2026-12-03)

- **Parti** (`tools/models/building_parts.py` → `parti_edifici.json`): i 12 tipi di edificio hanno muri, tetto, solai e una parte portante (vani scala, capriate, pilastri, canna), da 2 a 14 parti, con il profilo a spigoli della variante intatta. In gioco ogni edificio è scalato alle sue misure e le parti si scalano con lui.
- **Regole proprie** (`Target.structure`): un tetto, un muro o un solaio fuori uso è uno **sfondamento** (gravemente danneggiato); cede la parte portante, o metà dei muri, o resta meno di un terzo della struttura: **crollo**. Niente incendio né immobilizzazione.
- **Corsa del carico**: dopo l'ultima parte superata il carico percorre al più 2,5 m nel vuoto, poi agisce. Un carico sganciato non è un proiettile: sfondato un muro non attraversa la casa. Vale anche per i mezzi.
- **Proporzioni**: il carico leggero supera tegole e lamiera (classe 1) e un solaio leggero, a fatica la muratura (classe 2), mai il cemento armato (classe 3). Una casa perde il tetto in due o tre colpi e crolla solo dopo una cinquantina.
- **In gioco**: l'edificio colpito viene cercato fra le istanze della mappa; quando il danno lo richiede l'istanza lascia il posto alla variante danneggiata o crollata dello stesso modello (già previste da `buildings.py`), con un polverone proporzionato alla mole. Hangar, campanile, silos e ciminiera non hanno la variante danneggiata: restano interi fino al crollo.
- **Regole d'ingaggio**: una struttura colpita dentro una zona autorizzata vale +5, +15 o +30; chiesa e campanile sono **luoghi di culto**: colpirli costa −300 ovunque.

Immagine: `design/mappa/w9_edificio_colpito.png` (lo stesso capannone intatto, sfondato, crollato).

- **Incendio nel tempo** (`mel::hit::burn`, 2026-12-04): dal serbatoio il fuoco passa alle parti entro un metro e mezzo, più in fretta se bruciano bene e più piano se sono protette; un autocarro è consumato in cinque minuti e mezzo, poi l'incendio si spegne. In gioco le parti raggiunte dal fuoco si anneriscono, quelle consumate bruciano.
- **Mole degli edifici** (`scaleStructure`): i punti struttura crescono con le due misure maggiori dell'edificio, fra metà e quattro volte quelli del modello.

## Strutture a pezzi (2026-12-04)

- **Pezzi** (`building_parts.py` → `<dati>/modelli/edifici_parti`, importati in `/Game/Modelli/EdificiParti` con `MEL_NANITE=0`): la variante intatta di ogni edificio è divisa nei pezzi delle sue parti esterne (ogni muro, il tetto, l'annesso…), più un «resto». Ogni pezzo ha anche le facce viste da dentro, scure (materiale `M_Interno`), così tolto un muro gli altri non spariscono. Le parti interne (solai, vani scala, capriate, pilastri) hanno un pezzo proprio, la loro scatola; il pavimento resta sempre. 313 mesh per 12 edifici (con le campate).
- **Assegnazione**: i muri veri stanno spesso più dentro dell'ingombro (gronde, balconi), quindi per assegnare i triangoli la scatola di un muro si ispessisce di 1,1 m; il calcolo del colpo usa le scatole vere. Al «resto» va fra lo 0 e il 4 % dei triangoli (19 % per l'hangar).
- **In gioco**: dal primo colpo l'edificio lascia l'istanza della mappa e viene disegnato a pezzi; ogni parte messa fuori uso perde il suo pezzo, con un polverone proporzionato alla parte, e da lì si vede dentro. Quando l'edificio cede resta la variante crollata intera. La variante «danneggiata» intera serve solo ai modelli senza pezzi (oggi nessuno).
- **Salvataggio**: come prima (`danni.sav`); alla ripresa l'edificio torna a pezzi con le parti mancanti.
- **Campate** (`campate` in `building_parts.py`): muri e tetti esterni sono divisi in campate di circa 5 m lungo il lato lungo (al più 8), e i tetti larghi almeno 5 m anche in due falde; i punti della parte si dividono fra le campate. Una casa passa da 6 a 13–16 parti, un condominio a 43–47. La mesh viene tagliata sui confini delle campate (`taglia`), così ogni triangolo sta in una campata sola. Cede il tratto colpito, non il muro o il tetto intero. La regola del crollo non cambia (parte portante, metà dei muri contati per campata, meno di un terzo della struttura).
- **Macerie**: ai piedi di ogni parte esterna caduta restano blocchi (materiale `M_Macerie`), tanti quanti ne chiede la sua lunghezza: un muro cade ai suoi piedi e un po' fuori, un tetto dentro, sul pavimento. La disposizione dipende solo dall'edificio e dalla parte, quindi alla ripresa torna uguale.
- **Campate danneggiate** (2026-12-04): una campata esterna colpita ma ancora in piedi, sotto il 55 % dei suoi punti, si annerisce (muri e tetto prendono `M_Annerito`, la faccia interna resta com'è) e non torna indietro. Visto di lato: la campata di tetto sopra un muro caduto è più scura della falda accanto (`design/mappa/w19_campata_annerita.png`).
- **Quanto regge una casa, con le campate** (misurato in gioco il 2026-12-04, casa da 13 × 10 m, carico leggero): una singola campata di muro cade in circa quattro colpi di lato sullo stesso tratto; con colpi sparsi dall'alto la casa crolla al **109° colpo**, dopo aver perso sette parti (prima delle campate crollava verso il 54°); con 200 colpi di lato tutti sullo stesso tratto **non crolla**: cadono due campate di muro e tre di tetto, il resto resta in piedi. Le campate rendono il danno locale più rapido e il crollo dell'insieme più lento, che è il comportamento voluto.
- **Limiti**: una campata è alta quanto il muro (in un condominio cede dal suolo al tetto). L'annerimento è uniforme su tutta la campata, senza il segno del punto colpito. **Ripresa di una partita salvata, vista di lato** (2026-12-04): la casa torna a pezzi con la campata di muro mancante, l'interno a vista e le macerie al loro posto (`design/mappa/w19_casa_ripresa.png`, all'alba); l'annerimento si ricalcola dai punti rimasti, ma con quella luce non si distingue. I pezzi e le macerie non hanno collisione propria.

Immagine: `design/mappa/w17_casa_a_pezzi.png` (casa colpita dall'alto: tetto perso, si vede il solaio della soffitta).

## Conseguenze nel mondo (2026-12-04)

- **Convoglio colpito** (`Logistics::strikeConvoy`): un mezzo della colonna messo fuori gioco (immobilizzato o neutralizzato) resta sulla strada come **relitto**; il convoglio perde quel posto e la sua parte di carico (un'autocisterna porta la sua quota di carburante, un autocarro la sua quota del resto), si ferma 15 minuti a riordinarsi e riparte senza di lui. Perso l'ultimo mezzo, il convoglio è perso. Il deposito di destinazione riceve solo il carico rimasto. Evento `convoglio.colpito` nel registro del mondo.
- **Colonna ridotta**: i posti persi si saltano (maschera `gone`), gli altri mezzi tengono il loro posto: nessun salto in avanti.
- **Relitti**: bersagli a sé (chiave propria), disegnati entro tre chilometri, colpibili di nuovo, con il loro incendio che avanza.
- **Salvataggio**: posti persi, carico perso e sosta stanno nel salvataggio del mondo; danni dei mezzi, relitti e apparati fuori servizio in `danni.sav` accanto al mondo (punti rimasti parte per parte, incendio, posa). I danni di un convoglio arrivato si lasciano cadere. Anche gli **edifici colpiti** sono in `danni.sav` (modello, posa, punti rimasti): alla ripresa l'istanza della mappa viene ritrovata per modello e posizione e sostituita con la variante sfondata o crollata, senza polverone.

Immagine: `design/mappa/w15_convoglio_colpito.png` (colonna ferma, due relitti che fumano).

## Verifica

- Conseguenze: nucleo `logistica_convoglio_colpito` (carico secco da 22,0 a 14,7 t al primo colpo, sosta, ripartenza, salvataggio, perdita con l'ultimo mezzo). In gioco, il 4 giugno alle 13:24 (`-MelGiorni=3 -MelOra=13.4 -MelElencaConvogli`, poi `-MelColpisciConvoglio=7` sopra la colonna): due relitti, convoglio in sosta; danni scritti e riletti uguali (3 su 3). Con 14 colpi: sei relitti e convoglio perso. Ripresa fra due partite vere: nella prima un ricovero di Kestria neutralizzato e una casa sfondata (`-MelColpisciConvoglio=8 -MelColpisciQualsiasi -MelColpisciEdificio=160`, senza opzioni di mondo nuovo); nella seconda il registro dice «danni ripresi: 2 bersagli» e «1 edifici ritrovati». (Nell'immagine di allora la casa senza tetto era con ogni probabilità una rovina già presente nel villaggio, non quella ripresa: la conferma visiva è arrivata con la prova a pezzi, sotto.) Strutture a pezzi: `-MelColpisciEdificio=14` su una casa, il registro dice «perde tetto» e «perde annesso» e dall'alto si vede il solaio; ripresa fra due partite con la casa che torna a pezzi. Campate: sei colpi concentrati (`-MelColpiConcentrati`) tolgono solo «tetto, falda sud, campata 1», e alla ripresa la casa ha quel quarto di tetto mancante (`design/mappa/w18_tetto_a_campate.png`); quaranta colpi di lato (`-MelColpiDiLato`) tolgono «muro sud, campata 1» e la campata di tetto sopra, con la struttura al 70 %. Vista di lato (`-MelVistaEsterna=22`, telecamera di prova staccata dal drone): la casa con una campata di muro e una di tetto mancanti, l'interno scuro con il solaio e le macerie ai piedi (`design/mappa/w19_casa_muro_caduto.png`). Edificio grande (`-MelEdificioTipo=Condominio_5 -MelColpisciEdificio=120 -MelColpiDiLato` a Kostenhorod): cadono due campate di facciata e si vedono i solai (`design/mappa/w19_condominio_campate.png`, in parte coperto dagli alberi). Non visti: capannone, chiesa, hangar e gli altri; il crollo dopo le campate. **Relitti di convoglio ripresi fra due partite** (2026-12-04, con `-MelSalvaComunque`, che salva anche un mondo portato avanti con `-MelGiorni`): nella prima partita due autocarri di una colonna messi fuori gioco il 4 giugno alle 13:24; nella seconda il mondo riparte a quell'ora, il registro dice «danni ripresi: 3 bersagli, di cui 2 relitti», e dall'alto si vedono i mezzi fermi sulla strada, uno ancora in fiamme (`design/mappa/w15_relitti_ripresi.png`). **Il convoglio riparte**: nella partita ripresa, con il tempo del mondo accelerato (`-MelScalaTempo=120`), il convoglio colpito due volte finisce le soste, riparte con i quattro mezzi rimasti e arriva a destinazione dopo 63 minuti di viaggio (registro del mondo: «convoglio.colpito» due volte, poi «convoglio.arrivato»).

- Nucleo: colpo dall'alto sul cassone, motore che ferma il colpo, colpo deviato di striscio, colpo mancato con effetto d'area che cala con la distanza, serbatoio e incendio (23 su 40), apparato fuori servizio, determinismo.
- In gioco (`-MelCarico=0.6 -MelBersaglio=autocarro -MelStartAlt=20 -MelSganciaDopo=1`): bersaglio trovato, colpo calcolato, riquadro disegnato (`design/mappa/w9_analisi_del_colpo.png`).
- Strutture: nucleo (casa colpita dall'alto e di lato, crollo al 54° colpo); in gioco `-MelColpisciEdificio=12` e `=160` sul capannone del campo droni, visti dall'alto.
- Estetica (`-MelBersaglio=autocisterna -MelBersaglioAvanti=-18 -MelColpiDiProva=3 -MelStartAlt=3`): pezzi anneriti e bruciati, fiamme e fumo visti di lato e dall'alto.
- **Non verificato**: urto diretto del drone contro un bersaglio; mezzi immobilizzati e relitti in una partita vera; disturbatore che tace dopo il colpo; l'animazione del riquadro e la palla di fuoco viste in movimento (solo immagini ferme). Gli effetti di notte sono stati visti in due immagini ferme (scoppio e incendio).

## Da fare

- **Effetti di livello superiore**: Niagara per fuoco e fumo con sequenze cotte, Chaos per i pezzi che si staccano e cadono con la fisica. Si costruiscono nell'editor grafico di Unreal.
- **Strutture a pezzi**: campate divise anche per piano negli edifici alti; il segno del punto colpito.
- Il colore di un mezzo civile può cambiare tonalità quando viene colpito (da istanza a pezzi).
- Più tipi di carico, con spinta ed effetto d'area diversi.
