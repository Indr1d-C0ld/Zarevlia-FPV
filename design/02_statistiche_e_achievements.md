# Zarevlia FPV — Statistiche e achievements (piattaforma interna)

Stato: **approvato** (102 statistiche, 455 achievements, regola sugli aiuti, 30 gradi) · 2026-11-25; al 2026-12-04: 111 statistiche e 475 achievements (§6)

Requisiti:
- sezione di statistiche **cumulative globali e di sessione** molto ampia;
- **achievements numerosi e vari**, gestiti da una **piattaforma interna** al gioco: niente Steam, niente servizi online;
- tutti i testi in **italiano e inglese**.

## 2. File del catalogo (fonte unica di verità)

| File | Contenuto |
|---|---|
| [`achievements/statistiche.py`](achievements/statistiche.py) → `statistiche.csv` | 102 statistiche: id, categoria, tipo, unità, ambiti, dimensioni, nome e descrizione IT/EN |
| [`achievements/achievements.py`](achievements/achievements.py) → `achievements.csv` | 455 achievements: id, categoria, serie, livello, punti, rarità, nascosto, condizione, prerequisito, titolo e descrizione IT/EN, ricompensa |
| [`achievements/regole.py`](achievements/regole.py) → `regole_eventi.csv` | 105 regole evento → statistica (operazione, valore, filtro), con le regole generali sulle violazioni e sui monouso; copre tutte le 102 statistiche |
| [`achievements/valida.py`](achievements/valida.py) | Controlli automatici: id unici, statistiche e prerequisiti esistenti, testi IT/EN presenti, titoli non ripetuti, **nessun termine reale** (lista di termini da evitare, tenuta fuori dal repository). Esito attuale: 0 errori |

I CSV verranno importati come DataTable di Unreal. Aggiungere un achievement non richiede codice: basta una riga.

## 3. Statistiche

### Tipi
- **COUNT**: conteggio di eventi (decolli, colpi a segno…).
- **SUM**: somma di una quantità (distanza, mAh, fibra srotolata…).
- **TIME**: durata accumulata (tempo di volo, tempo sotto disturbo…).
- **MAX / MIN**: record (velocità massima, giro più veloce…).
- **STREAK**: serie consecutiva; conserva anche il record.
- **SET**: valori distinti (località sorvolate, componenti provati…).
- **RATIO**: derivata da altre statistiche (precisione); non viene salvata.

### Ambiti
- **Sortita**: dall'armamento dei motori alla fine del volo.
- **Missione**.
- **Sessione di gioco**: dall'avvio alla chiusura.
- **Carriera**: totale.

Per ogni statistica MAX, MIN e STREAK si salva il **record personale** con data, località, drone e missione.

### Categorie (statistiche di base)

| Categoria | N. | Esempi |
|---|---:|---|
| Volo | 22 | tempo per modalità, drone, meteo, stagione e luce; distanza; velocità, quota, raggio e accelerazione massimi; volo radente; passaggi stretti; flip |
| Energia | 10 | mAh e Wh; corrente di picco; tensione minima per cella; rientri in riserva; schianti per batteria scarica; surriscaldamenti; decolli nel gelo; efficienza |
| Collegamento | 9 | tempo sotto disturbo; perdite e recuperi di segnale; cambi di canale; fibra srotolata e rotture; volo tramite ripetitore; disturbatori neutralizzati |
| Combattimento | 16 | sganci, colpi, precisione; distrutti e immobilizzati per classe; colpi critici per zona; bersagli in movimento; attacco più lontano; alto valore; intercettazioni; griglie superate; valore distrutto |
| Ricognizione | 6 | bersagli individuati; tiri d'artiglieria corretti; km² ricogniti; rilevamenti termici; ordigni; scorta dall'alto |
| Regole d'ingaggio | 6 | identificazioni positive; violazioni; fuoco amico; attacchi annullati; serie di missioni pulite; rese accettate |
| Perdite | 7 | droni persi per causa; schianti; eliche rotte; abbattuti; linee elettriche; danni dal proprio carico; serie senza perdite |
| Missioni e carriera | 12 | iniziate, completate e fallite per tipo, località e difficoltà; obiettivi secondari; missioni perfette; serie; tempi record; capitoli; ondate; giorni di servizio; punti |
| Addestramento | 6 | corsi; tempo al poligono; porte; giri; giro più veloce; gare vinte |
| Officina e hardware | 8 | configurazioni create; componenti provati; volo con configurazioni proprie; peso massimo al decollo; regolazioni PID; tempo con radiocomando e con gamepad; calibrazioni |

### Presentazione
- **Fine sortita e fine missione**: riepilogo con grafici. Per esempio tensione e corrente nel tempo, traccia di volo sulla mappa, eventi di disturbo, colpi.
- **Carriera**: pannelli per categoria, filtri per dimensione (es. "colpi per classe con Vespra-F in inverno"), record personali, storico delle ultime 100 missioni con andamento.
- **Esportazione** delle statistiche in CSV e JSON per chi vuole analizzarle fuori dal gioco.

## 4. Achievements

### Composizione (455)

| Famiglia | Quanti | Descrizione |
|---|---:|---|
| Serie a livelli | 56 serie × 5 = **280** | Livelli I–V su una statistica di carriera (es. *Ore di volo I–V*: 1, 10, 50, 100, 500 ore) |
| Serie per classe di bersaglio | 15 × 3 = **45** | 1, 10, 50 distrutti per classe (es. *Cacciacarri*, *Niente salve*, *Frequenze libere*) |
| Serie per famiglia di drone | 8 × 3 = **24** | 1, 10, 50 ore con ciascuna famiglia; al III livello si sblocca una livrea |
| Località e stagioni | 11 + 4 = **15** | 5 missioni in ogni località; 10 ore di volo in ogni stagione |
| Unici | **91** | Imprese, abilità, situazioni, regole d'ingaggio, ambiente, officina, hardware, 7 nascosti (+3 nelle altre categorie) |

**Punti e rarità**:
- Le serie valgono 5, 10, 20, 40 e 80 punti per livello; gli unici da 5 a 80 punti, secondo la difficoltà. Totale: 12.095 punti.
- Rarità: comune 114, non comune 118, raro 103, epico 62, leggendario 58.

### Esempi di achievements unici
- **Sotto la cupola**: colpire un bersaglio in RF dopo un minuto dentro un disturbo a cupola.
- **A memoria** (nascosto): colpire dopo aver perso il video per almeno 2 secondi.
- **Dieci chilometri di filo**: colpire dopo aver srotolato 10 km di fibra.
- **Il prezzo giusto**: rinunciare a un bersaglio di alto valore perché troppo vicino a civili.
- **Onore al reparto**: completare la campagna senza violazioni delle regole d'ingaggio.
- **Controbatteria**: individuare un pezzo d'artiglieria e farlo distruggere dalla nostra artiglieria entro 5 minuti.
- **Batteria al caldo**: volare a −15 °C e rientrare con almeno il 20% di carica.
- **Rasputa**: distruggere un mezzo impantanato nel fango.

Il tono è professionale e documentaristico: nessuna derisione del nemico. L'umorismo leggero è riservato a errori e curiosità del pilota (*Spazio aereo condiviso*: scontrarsi con un uccello).

### Regole di validità
- **Aiuti e trucchi** (deciso): con aiuti attivi (batteria infinita, pausa tattica, invulnerabilità) gli achievements di sortita e missione non si sbloccano. Le statistiche si registrano comunque, in un archivio separato marcato "assistito", che non conta per la carriera.
- **Regole d'ingaggio**: i bersagli colpiti in violazione non contano per le statistiche di combattimento.
- **Difficoltà**: alcuni achievements richiedono una difficoltà minima (*Veterano*, *Realistica*).
- **Monouso**: per gli FPV monouso un colpo a segno non conta come "drone perso".

### Ricompense
Solo estetiche, nessun vantaggio in combattimento:
- livree dei droni;
- toppe del reparto (fittizie);
- titoli del profilo, assegnati al V livello di ogni serie;
- temi dell'OSD.

### Gradi di carriera (approvati)
I punti degli achievements fanno salire di grado il profilo, su 10 gradi con 3 livelli ciascuno (30 in tutto). I nomi descrivono la carriera di un operatore, non sono gradi militari reali. Le soglie crescono progressivamente: il grado massimo richiede 10.000 punti, circa l'83% dei 12.095 disponibili. Catalogo: [`achievements/gradi.py`](achievements/gradi.py) → `gradi.csv`.

| Grado (livelli I–III) | English | Punti dal livello I al III |
|---|---|---|
| Recluta operatore | Operator Recruit | 0 – 80 |
| Allievo operatore | Operator Trainee | 170 – 425 |
| Operatore | Operator | 585 – 985 |
| Operatore scelto | Senior Operator | 1.215 – 1.745 |
| Pilota d'attacco | Strike Pilot | 2.045 – 2.695 |
| Capo equipaggio | Crew Chief | 3.050 – 3.825 |
| Capo squadra | Team Leader | 4.240 – 5.125 |
| Istruttore | Instructor | 5.595 – 6.590 |
| Comandante di sezione | Section Commander | 7.115 – 8.215 |
| Maestro operatore | Master Operator | 8.795 – 10.000 |

### Interfaccia
- Notifica allo sblocco (titolo, icona, punti, rarità).
- Galleria filtrabile per categoria e rarità, con barre di avanzamento per le serie.
- I nascosti mostrano solo un indizio finché non vengono sbloccati.
- Cronologia degli sblocchi, percentuale di completamento, prossimi achievements vicini allo sblocco.

## 5. Architettura tecnica (Unreal Engine 5.6, C++)

| Componente | Ruolo |
|---|---|
| **Bus degli eventi di gioco** | I sistemi di gioco (volo, energia, radio, combattimento, missioni) pubblicano eventi con GameplayTag + valore + contesto (drone, classe bersaglio, località, meteo…). Nessun sistema scrive direttamente le statistiche |
| **`UMelStatsSubsystem`** (GameInstanceSubsystem) | Carica le definizioni dalla DataTable. Applica le **regole evento → statistica** (anch'esse dati, con filtri `FGameplayTagQuery`). Mantiene i quattro ambiti e le ripartizioni per dimensione. Segnala ogni variazione |
| **`UMelAchievementsSubsystem`** | Interpreta le condizioni. Tiene un **indice inverso statistica → achievements**, così a ogni variazione controlla solo quelli interessati. Gestisce prerequisiti, avanzamento, sblocchi, punti e gradi |
| **Persistenza** | Salvataggio locale per profilo, versionato e migrabile, con copie di sicurezza a rotazione e checksum contro corruzioni. Esportazione CSV e JSON |
| **Interfaccia di piattaforma** (`IMelPlatformBridge`) | Vuota di default. Permette in futuro di agganciare una piattaforma esterna senza toccare il resto. Nessuna dipendenza da Steam |
| **Test automatici** | Sequenze di eventi registrate → statistiche e sblocchi attesi; validazione del catalogo (`valida.py`) a ogni build |

Le condizioni del catalogo usano un piccolo linguaggio leggibile: `C(stat)`, `S(stat)`, `M(stat)`, filtri `[dim=valore]`, `evento(Tag)[…]`. In fase di importazione vengono tradotte in strutture dati (nessuna interpretazione di testo durante il gioco).

## 6. Stato dell'implementazione

**Motore C++ completato** il 2026-11-26 (`stats/`, 16 test sul catalogo reale): ambiti, ripartizioni per dimensione, regole, indice inverso, condizioni differite, eventi correlati, aiuti, prerequisiti, gradi, record, profilo con copie di sicurezza ed esportazione. Scelte emerse:
- le **regole evento → statistica**, previste come dati ma non ancora scritte, sono ora in `regole.py` → `regole_eventi.csv`;
- le dimensioni usate nei filtri delle condizioni (per esempio `terreno=girasoli`) vengono tracciate anche se non dichiarate nella statistica; i domini di "per ogni località/stagione" si ricavano dal catalogo (11 località, 4 stagioni: estate, autunno, fango, inverno);
- due condizioni hanno soglie simboliche (`tutti`, `tutti_i_corsi_base`): le fissa il contenuto del gioco con `setConstant`;
- le clausole con termini che possono peggiorare si valutano a fine sortita o missione (8 achievements), così "5 minuti in acro senza schianti" non si sblocca prima dello schianto.

**Collegato al gioco** il 2026-12-04 (`UMelStatsSubsystem`, piano M5–M6 in [00](00_piano_di_sviluppo.md)):
- **Profilo**: `Saved/Profili/<nome>/carriera.sav`, con le copie di sicurezza del motore; il profilo in uso lo decide `UMelProfileSubsystem` ([00](00_piano_di_sviluppo.md), M2). Si salva a fine sortita, a fine missione, ogni minuto e all'uscita. Con le opzioni di prova che fanno partire un mondo nuovo il profilo **non si legge e non si salva**: le prove non sporcano la carriera.
- **Eventi pubblicati**: `Session.Started`, `Session.Tick`; `Flight.Armed`, `Flight.Takeoff`, `Flight.Tick` (ogni mezzo secondo: distanza, velocità, quota, distanza dal decollo, volo radente), `Flight.Landed`; `Link.Lost`, `Link.Recovered`; `Loss.Crash`, `Loss.Drone` (causa `impatto_bersaglio` per un drone impiegato in un attacco: non è una perdita); `Combat.Release`, `Combat.Hit`, `Combat.Destroyed`, `Combat.Disabled`, `ROE.Violation`, `ROE.FriendlyFire`; `Mission.Started`, `Mission.Completed`, `Mission.Failed`. La sortita va dall'armamento al disarmo o alla perdita; la missione dall'accettazione al debriefing.
- **Avvisi**: achievement sbloccato o grado raggiunto in alto a destra per sei secondi, uno alla volta (`design/mappa/w21_avviso_achievement.png`).
- **Verifica**: in una prova d'attacco si sbloccano «Contatto» e «Primo volo» (10 punti); con `-MelProfilo=Prova` in due partite di seguito la seconda riprende il profilo con i due sblocchi e non li annuncia di nuovo.
- **Non ancora pubblicati** (33 eventi su 52): capriole e passaggi stretti, batteria e motori, salti di canale e fibra, ricognizione, addestramento, officina, taratura, campagna. «Distanza dal pilota» è misurata dal punto di decollo. `valore_bersaglio` vale 1 per ogni bersaglio. Gli aiuti (`setAidsActive`) non sono ancora collegati: il volo con i comandi automatici conta come gli altri.
- **Mancano** le schermate (statistiche, achievements, profilo) e le statistiche nuove per attacco, strutture e convogli.

**Catalogo ampliato** il 2026-12-04 per i sistemi nati dopo l'approvazione: 112 statistiche, 115 regole, 480 achievements (12 815 punti); poi 111, 114 e 475 tolta la fanteria, vedi sotto.
- Statistiche nuove (categoria Combattimento): attacchi con la carica d'urto, attacchi a segno, precisione degli attacchi, arrivo più veloce, cariche non innescate (per causa), campate abbattute (per ruolo), strutture crollate, convogli fermati, convogli annientati, incendi appiccati.
- Achievements nuovi: quattro serie a cinque livelli («Di muso», «Demolitore», «Strada chiusa», «Fiammata») e cinque unici («Senza ritorno», «A tutta velocità», «Tre su tre», «Giù tutto», «Nessuno è arrivato»).
- Eventi nuovi pubblicati dal gioco: `Strike.Detonated` (a segno, violazione, velocità), `Strike.Dud` (causa), `Structure.PartDown`, `Structure.Collapsed`, `Combat.Fire`, `Convoy.Struck`, `Convoy.Destroyed`. Come gli altri, non contano se il colpo è una violazione delle regole d'ingaggio.
- Verifica: `valida.py` senza errori; test del motore `motore_attacco_strutture_convogli` (18 test verdi); in gioco un attacco di prova è contato fra gli «attacchi con la carica d'urto» (il riepilogo di fine sessione nel registro elenca le statistiche non nulle). Non visti in gioco: gli sblocchi nuovi, campate, crolli, incendi e convogli (servono colpi dentro una zona autorizzata).
- **Attacco autorizzato provato fino in fondo** (2026-12-04): con il bersaglio di prova portato sul punto di un ingaggio accettato, l'attacco dà «a segno, +200 punti», sblocca «Battesimo del fuoco» e «Senza ritorno» e fa salire il grado; in una missione di prova si sblocca anche «Arruolato» e il debriefing riporta i **droni impiegati in attacco** (voce nuova, distinta dalle perdite). Corretto in quella prova: un colpo **fuori zona** contava come colpo valido per le statistiche; ora tutto ciò che non è a segno è una violazione e non sblocca nulla. Corretta anche la scrittura delle percentuali nelle schermate.
- **Altri eventi collegati** (2026-12-04): `Flight.Tick` porta ora le condizioni del volo (modalità, stazionario, giorno o notte, nebbia, vento, temperatura dell'aria, carica ed energia consumate, corrente massima, tensione per cella, disturbo, video degradato, ripetitore, metri di fibra, comando), quindi contano tempo in acrobatico, volo notturno, nella nebbia, col vento, nel gelo, consumi, tempo sotto disturbo e con il video degradato. Nuovi: `Flight.Flip` (un giro intero di rollio o beccheggio), `Loss.PropStrike`, `Link.ChannelHop`, `EW.Neutralized` (un apparato messo fuori servizio con un colpo a segno). Provato: in un volo notturno automatico compaiono volo notturno, carica, energia, corrente e tensione. Non provati: capriole, eliche, cambio di canale, apparati. Restano fuori: rottura della fibra, surriscaldamento dei motori, cambio batteria, ricognizione, addestramento, officina, taratura.
- **Ancora quattro eventi** (2026-12-04): `Recon.AreaSurveyed` (area ricognita, a blocchi di 0,05 km², dal progresso dei compiti di ricognizione), `Recon.Spotted` (un disturbatore trovato), `Link.FiberBreak` (la fibra si rompe in volo) e, in `Flight.Landed`, l'atterraggio di precisione (entro tre metri dal punto di decollo). Sono collegati 34 eventi su 58. Provato poi l'**atterraggio** con una discesa automatica (`-MelStartAlt=12 -MelAtterraDopo=4`): a terra dopo 16 s, disarmo, «Decolli 1, Atterraggi 1», sortita chiusa senza perdite. La prova ha fatto emergere un difetto: l'atterraggio si contava solo se il drone restava armato e fermo a terra, quindi chi disarmava appena toccato (cioè quasi tutti) non lo vedeva mai contato; ora conta anche il disarmo a terra dopo un volo, con il drone intero. In quella prova il drone è sceso a 53 m dal punto di partenza per il vento: giustamente non di precisione. Provato poi anche l'**atterraggio di precisione** riuscito: con `-MelAtterraPreciso` il pilota di prova torna prima sopra il punto di decollo (prua verso il punto, avanti piano, con un termine che compensa il vento) e scende correggendo la deriva. Con `-MelStartAlt=12 -MelAtterraDopo=10 -MelAtterraPreciso`: partito da 40 m di deriva, a terra dopo 86 s a 1,9 m dal decollo, «Atterraggi 1, Atterraggi di precisione 1». La guida è rozza (oscilla di due-quattro metri attorno al punto mentre scende): basta a provare il conteggio, non dice nulla su quanto sia facile riuscirci a mano.
- **Gli altri tre eventi provati in gioco** (2026-12-04):
  - *Area ricognita*: missione di prova con il drone dentro la zona di ricognizione (`-MelMissione=ingaggio -MelStartX=12000 -MelStartY=-7400 -MelStartAlt=200 -MelVolaAlCompito`): «Area ricognita 0,8 km²». In quella prova mancava `-MelPitch`, quindi il drone ha attraversato la zona portato dal vento invece di girarci dentro: basta per il conteggio, non è una ricognizione volata.
  - *Disturbatore trovato*: opzioni di prova nuove `-MelElencaCompiti` (compiti offerti e disturbatori avversari con posizione, livello e stato), `-MelAccendiDisturbatore=<id>` (lo accende per sei ore; nel mondo `forceEmitterOn`, solo per le prove) e `-MelOffriCompito=<tipo>` (3 = ricerca; riprova finché il mondo non ha fatto un passo). A mondo nuovo i disturbatori avversari sono tutti spenti e il comando non può offrire la ricerca: è il comportamento voluto (si accendono a turni di ore), non un difetto. Con `-MelScalaTempo=6 -MelStartX=-970 -MelStartY=1447 -MelAccendiDisturbatore=22 -MelOffriCompito=3 -MelStartAlt=120`: compito offerto dopo 12 s, completato dopo venti secondi entro 500 m dall'apparato (+300 punti), «Bersagli individuati 1».
  - *Rottura della fibra*: drone a fibra partito in volo e spinto in avanti (`-MelDrone=F -MelStartAlt=40 -MelPitch=0.5`): fibra tagliata dalle eliche dopo pochi metri, «Rotture della fibra 1», «Perdite di segnale 1». C'è anche `-MelBobina=<m>` per una bobina corta; la rottura per bobina finita non è stata vista, perché le eliche hanno tagliato prima.
  - **Difetto trovato e corretto**: «Tempo di gioco» contava circa un sessantesimo del vero (5 s dopo mezzo minuto di volo). Il contatore scatta una volta al secondo ma sommava la durata dell'ultimo fotogramma; ora misura l'intervallo con l'orologio (53 s in una prova di 45 s più il caricamento). Lo stesso errore rallentava il salvataggio periodico delle statistiche, pensato ogni minuto e in pratica ogni ora circa; il salvataggio a fine sortita e all'uscita non ne dipendeva.
  - **Fibra rotta in volo: drone perso** (deciso dall'utente il 2026-12-04). Un drone a fibra non ha altro collegamento: se la fibra si rompe in volo, dove scende resta. Quando tocca terra o si disarma la sortita si chiude con `Loss.Drone` (causa `fibra_rotta`), senza atterraggio e senza «sortita senza perdite», anche se a terra è arrivato intero; conta come drone perso anche nel debriefing della missione. Una fibra rotta a terra, prima del decollo o dopo l'atterraggio, non è una perdita. Riprovato (`-MelDrone=F -MelBobina=150 -MelStartAlt=40 -MelPitch=0.5`): «Rotture della fibra 1, Droni persi 1», nessun atterraggio. Senza `-MelBobina` nella stessa prova la fibra non si è rotta (895 m srotolati): il taglio delle eliche alla partenza in volo dipende dal caso. Vista poi anche la **fine della bobina** (`-MelBobina=400 -MelPitch=0.9`): «FIBRA ROTTA (fine_bobina) a 400 m di cavo», drone perso a 263 m dal decollo. Con meno spinta in avanti (`-MelPitch` 0,3–0,5) e bobina corta le eliche tagliano sempre subito: il drone, più leggero, viene spinto indietro dal vento verso il proprio cavo; non dipende dalla lunghezza della bobina. Quella prova ha fatto emergere un altro difetto, corretto: dopo la perdita il drone ancora armato rimbalzava e si contava un atterraggio; ora dopo una perdita per fibra rotta non si contano più decolli né atterraggi fino al prossimo armamento.
- **Statistiche globali** (schermata nuova nel menu): lo stato della campagna (data, giorni, punteggio del reparto, convogli e formazioni dei due lati, spostamento del fronte, compiti, relitti, edifici colpiti) e il confronto fra i profili del computer (grado, punti, achievements, tempo di volo, sortite, colpi, missioni), letti dai loro file di carriera. Vista in immagine con un profilo solo (`design/mappa/w22_menu_globali.png`) e poi con due profili di prova, ciascuno con un volo breve (`design/mappa/w24_menu_globali_due_profili.png`): due righe con grado, punti, achievements, tempo di volo (16 s e 33 s) e sortite di ciascuno, quello in uso evidenziato. Nota per le prove: `-MelOra`, `-MelMondoNuovo`, `-MelSeme` e `-MelGiorni` rendono la sessione una prova che non salva le statistiche.
- **Riepilogo di fine sortita** (2026-12-04): alla fine di ogni sortita il sottosistema fotografa le statistiche dell'ambito «sortita» che hanno un valore e gli achievements sbloccati in quella sortita (compresi quelli decisi alla sua fine). Un avviso «sortita conclusa» rimanda alla voce **Ultima sortita** del menu di pausa, che le mostra per categoria con gli sblocchi a fianco. Provato dopo un attacco autorizzato: 17 statistiche, 5 sblocchi, 45 punti (`design/mappa/w22_menu_ultima_sortita.png`). La corrente massima di 218 A letta in quella prova è coerente con il simulatore: ogni motore è limitato a 55 A (`presets.cpp`), quindi quattro a piena potenza arrivano a 220 A, e la prova forzata li porta lì.
- **Drone impiegato e «rientrare integro»** (2026-12-04): un drone finito sul bersaglio non è una perdita, ma nemmeno un drone rientrato. Statistica nuova «Droni impiegati in attacco» (`Stat.Loss.Expended`); «Corrente di spunto» e «Riacquisito», che chiedono di rientrare, ora richiedono anche che il drone non sia stato impiegato; una sortita con la carica d'urto non allunga la serie «Torna sempre» (drone riutilizzabile). Catalogo: 112 statistiche, 115 regole, 475 achievements. Test del motore `motore_drone_impiegato_non_rientra`; riprovato in gioco.
- **Tolte il 2026-12-04**, per decisione dell'utente: la statistica «Fanteria neutralizzata» (`Stat.Combat.Infantry`), la sua regola e la serie «Trincea» (5 achievements, 155 punti). Dal 2026-12-03 le persone restano astratte e non sono bersagli, quindi quelle voci non si potevano più ottenere. Il catalogo è ora di **111 statistiche, 114 regole, 475 achievements** (12 660 punti).

## 7. Decisioni da prendere

1. ~~Dimensione e composizione del catalogo~~: approvate.
2. ~~Regola sugli aiuti~~: decisa, con aiuti attivi gli achievements di sortita e missione restano bloccati; le statistiche vanno nell'archivio "assistito" che non conta per la carriera.
3. ~~Nomi dei 30 gradi~~: approvati.
