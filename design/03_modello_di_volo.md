# Zarevlia FPV — Modello di volo (specifica tecnica)

Stato: **approvato** (1 kHz, scala Betaflight, danni parziali, frizione del gas sul gamepad) · 2026-11-25

Obiettivo: una fisica del multirotore **profonda e coerente**. Ogni comportamento deve nascere da grandezze fisiche misurabili (Kv, resistenza degli avvolgimenti, coefficienti dell'elica, chimica delle celle, aerodinamica), non da curve di comodo. I dati dei componenti devono essere **validati automaticamente**.

## 2. Architettura

| Strato | Contenuto | Frequenza |
|---|---|---|
| **Nucleo di simulazione** (libreria C++ indipendente da Unreal) | corpo rigido a 6 gradi di libertà, motori, eliche, batteria, aerodinamica, termica, sensori, controllore di volo | **1 kHz** fisso, con sotto-passi |
| **Integrazione Unreal** | callback di fisica asincrona di Chaos a passo fisso; collisioni; vento dal mondo; pubblicazione degli eventi per le statistiche | passo fisso fisica, interpolazione al frame |
| **Dati** | DataTable dei componenti con grandezze fisiche; preset; profili PID; profili di rates | — |
| **Strumenti** | banco prova virtuale, registro di volo tipo "blackbox", validazione dei dati | fuori gioco e in gioco |

Il nucleo indipendente da Unreal si può testare con test unitari e confrontare con un modello di riferimento in Python. È lo stesso codice che gira nel gioco.

## 3. Modelli fisici

### 3.1 Corpo rigido
- Massa e **tensore d'inerzia calcolati dalla configurazione**: ogni componente è una massa con posizione e forma (telaio, bracci, motori, batteria, carico, antenne). Spostare la batteria o il carico cambia baricentro e inerzia.
- Integrazione semi-implicita con quaternioni.
- Sgancio del carico: variazione istantanea di massa, baricentro e inerzia, con reazione sul drone.

### 3.2 Motore brushless e ESC

**Grandezze del motore**: Kv; Kt = 60/(2π·Kv); resistenza degli avvolgimenti R; corrente a vuoto I₀; inerzia del rotore; massa.

**Equazioni**:
- I = (V_motore − ω/Kv_rad) / R, limitata dall'ESC.
- Coppia = Kt·(I − I₀).
- Dinamica: J·dω/dt = Kt·(I − I₀) − Q_elica − attrito.
- Ne segue naturalmente la **risposta non istantanea** (spool-up). Il drone pesante risponde più lentamente.

**ESC**:
- V_motore = duty × V_batteria.
- Limite di corrente.
- Idle dinamico (minimo regime in volo).
- Temperatura.
- Frenata attiva (influenza la stabilità nelle discese).

### 3.3 Elica
- Spinta T = C_T·ρ·n²·D⁴; coppia Q = C_P/(2π)·ρ·n²·D⁵.
- **C_T e C_P variano con il rapporto di avanzamento J = V/(n·D)**: in volo veloce la spinta cala, come nella realtà. Valori in tabella per diametro, passo e numero di pale.
- Masse e inerzie delle pale; danno parziale (pala scheggiata → spinta ridotta e vibrazione).

### 3.4 Aerodinamica
- **Resistenza del corpo** con aree e Cd per asse (frontale, laterale, superiore), ricavati dal telaio e dal carico montato.
- **Resistenza dei rotori** (forza H) proporzionale alla velocità: il drone "frena" naturalmente in avanti.
- **Portanza traslazionale**: più efficienza oltre pochi m/s.
- **Effetto suolo**: T_suolo / T = 1 / (1 − (R/4z)²) vicino al terreno, con R raggio dell'elica e z quota.
- **Propwash e stato di anello vorticoso**: scendendo nella propria scia a velocità vicine alla velocità indotta, la spinta diventa irregolare e calante, con oscillazioni. È l'effetto più riconoscibile per un pilota vero.
- **Densità dell'aria** dall'atmosfera standard, in funzione di quota e temperatura: in estate e in quota si ha meno spinta.
- **Vento**:
  - medio dal meteo;
  - turbolenza con modello di Dryden;
  - raffiche;
  - gradiente vicino al suolo;
  - ombre e scie di edifici, filari e colline;
  - deviazione del flusso intorno ai cumuli di scorie.

### 3.5 Batteria
- **Circuito equivalente** con resistenza serie R₀ e un ramo RC di polarizzazione.
- Tensione a vuoto in funzione di stato di carica e temperatura, per chimica (Li-ion, LiPo).
- **Freddo**: capacità disponibile ridotta e R₀ più alta, quindi calo di tensione marcato. Il volo invernale cambia davvero.
- **Calore**: I²R più polarizzazione, massa termica, isolamento, raffreddamento in funzione del flusso d'aria. Preriscaldare le batterie diventa una tattica.
- **Limiti**: C-rating (corrente massima), tensione minima per cella, **usura** (cicli, scariche profonde, temperatura) che riduce capacità e aumenta R₀.
- La **tensione del bus** alimenta tutto. Quando la batteria cede, motori, VTX e ricevitore ne risentono insieme.

### 3.6 Termica dei dispositivi
- Motori, ESC, batteria, VTX e controllore di volo: generazione di calore e raffreddamento convettivo proporzionale al flusso d'aria.
- Il **VTX a terra senza flusso d'aria si surriscalda**, come nella realtà.
- Soglie di avviso, riduzione automatica della potenza, guasto.

### 3.7 Sensori simulati
- **Giroscopio e accelerometro** con rumore, deriva, vibrazioni dei motori (crescono con eliche danneggiate o sbilanciate) e saturazione.
- **Barometro** con rumore e disturbo della scia vicino al suolo.
- **GPS** con precisione variabile, numero di satelliti, **disturbo e falsificazione** da parte della guerra elettronica.
- **Bussola** disturbata da linee elettriche e masse metalliche.

### 3.8 Collisioni e danni
- **Energia d'impatto** e punto di contatto decidono il danno per componente: eliche, bracci, motori, telecamera, antenne, batteria, carico.
- **Danni parziali**: un'elica scheggiata vibra e spinge meno; un braccio piegato sbilancia; un'antenna rotta riduce il collegamento.
- Soglie di partenza della taratura: 5 m/s schianto, 2,5 m/s colpo d'elica…
- **Modalità tartaruga**: dopo un ribaltamento, invertire due motori per raddrizzarsi, come in Betaflight.

## 4. Controllore di volo (stile Betaflight)

Obiettivo: chi vola davvero deve ritrovare **comandi, valori e sensazioni** familiari.

### Rates
- Tre modelli selezionabili: Betaflight (RC rate, super rate, expo), Actual (velocità al centro, velocità massima, expo) e Quick.
- Profili separati per gamepad e radiocomando.

### Anello di velocità angolare
- PID con D filtrato, **feedforward**, **I-term relax** (niente rimbalzi dopo i flip), anti-windup.
- **TPA**: attenuazione dei PID ad alto gas.
- PID **in scala Betaflight**, modificabili in volo dal menu OSD.

### Filtri
- Passa basso per giroscopio e D-term.
- Filtro dinamico notch sul rumore dei motori.
- Possibilità di sbagliare la taratura e sentirne gli effetti: motori caldi, oscillazioni.

### Mixer e gas
- Mixer per quad X, con tabelle per esarotori e ottorotori.
- Desaturazione / **airmode**: controllo anche a gas zero.
- Curva del gas (punto medio ed expo).

### Modalità

| Modalità | Comportamento |
|---|---|
| ACRO | Comandi di velocità angolare |
| ANGOLO | Inclinazione limitata |
| ORIZZONTE | Misto fra angolo e acrobatico |
| QUOTA | Barometro |
| POSIZIONE / LOITER | Richiede GPS: **inutilizzabile sotto disturbo GPS** |
| RIENTRO AUTOMATICO | Richiede GPS e bussola |

### Sicurezze
- Armamento solo a gas basso e drone quasi in piano.
- **Failsafe** a due stadi alla perdita del ricevitore: mantenimento, poi caduta o rientro se c'è il GPS.
- Cicalino per ritrovare il drone abbattuto.

### Aiuti per chi inizia
Livelli di aiuto selezionabili per chi inizia, con stabilizzazione e limiti più morbidi. Contano come aiuti per la regola degli achievements solo se alterano la fisica: per esempio batteria infinita sì, un profilo di rates più dolce no.

## 5. Comandi

| Dispositivo | Gestione |
|---|---|
| **TRUST GXT 542 Muta** (default) | Via SDL3. Mappatura predefinita mode 2: stick sinistro gas e imbardata, destro beccheggio e rollio. Grilletti per sgancio e armamento con conferma; pulsanti per modalità, telecamera, OSD. **Gas a molla**: il gas resta dove lo lasci solo con una "frizione" software (centro = hover) o in modalità QUOTA. Zona morta e curve configurabili. Profilo di rates dedicato, più dolce. Da verificare col dispositivo se si presenta come XInput o come HID generico |
| **Radiocomando reale via USB** (EdgeTX/OpenTX in modalità joystick, ricevitori collegati al PC) | Via SDL3 come joystick HID. Riconoscimento per VID/PID. **Calibrazione** degli estremi e del centro di ogni asse. Assegnazione dei canali; modi 1–4; interruttori per armamento, modalità, sgancio e cambio canale |
| Tastiera e mouse | Solo per menu e test |

Ogni profilo di comando si salva per dispositivo. La statistica `Stat.Hardware.*` registra il tempo per tipo di comando.

**Nucleo dei comandi implementato** il 2026-11-26 (`input/`, 9 test, uno dei quali in volo sul simulatore). Scelte emerse in implementazione:
- **innesto della frizione**: con la levetta del gas a molla al centro il gas vale l'hovering, quindi appena armato il drone decollerebbe da solo. Dopo l'armamento il gas resta al minimo finché la levetta non passa sopra il centro;
- armamento con il grilletto sinistro tenuto 1 s e il gas in basso; una sola pressione da armati disarma subito;
- spoletta con Back + Start tenuti 0,5 s; sgancio con il grilletto destro, solo a spoletta armata;
- radiocomando: l'interruttore d'armamento va visto spento almeno una volta all'accensione;
- in volo, al gas di hovering la salita rallenta da sola (l'aria in ingresso nelle eliche e la resistenza riducono la spinta): la frizione tiene il gas, non la quota. Per tenere la quota resta la modalità QUOTA.

Resta da fare il backend SDL3 in Unreal, con la verifica sul TRUST GXT 542 e su un radiocomando reale.

## 6. Telecamera e video (aspetti legati al volo)
- **Angolo della telecamera** (uptilt 0–60°) regolabile: cambia completamente il modo di volare veloce.
- Campo visivo, **distorsione dell'obiettivo**, effetto "jello" dovuto alle vibrazioni, latenza video, frequenza dei fotogrammi.
- **Analogico** con disturbi, fruscio e perdita di colore al calare del segnale; **digitale** che si blocca e "squadretta".
- Gli effetti di collegamento e guerra elettronica verranno da un modello radio dedicato (documento separato), che fornisce al video un rapporto segnale/rumore.

## 7. Dati dei componenti (nostri marchi di fantasia)

Ogni componente è una riga di DataTable con **grandezze fisiche**, non coefficienti di comodo:

| Componente | Campi principali |
|---|---|
| Motore (Halvo Dynamics) | dimensione statore, Kv, R avvolgimenti, I₀, massa, inerzia del rotore, corrente e temperatura massime, capacità termica |
| Elica (Ferrolume) | diametro, passo, pale, tabelle C_T/C_P in funzione di J, massa, resistenza agli urti |
| Cella (Celdra Power) | chimica, capacità, curva tensione–stato di carica–temperatura, R₀ e polarizzazione, massa, dimensioni, limiti di corrente e temperatura |
| Pacco batteria | serie e parallelo, connettore (resistenza), isolamento, posizione |
| Telaio | geometria dei bracci, massa, aree e Cd per asse, rigidità, punti d'attacco |
| ESC, controllore di volo, ricevitore, VTX (Ondalink), antenne (Arcspire), telecamera, GPS, supporto del carico, bobina di fibra | massa, consumo, dissipazione termica, parametri specifici |

**Validazione automatica** con uno script, come per gli achievements:
- coerenza delle unità e degli intervalli plausibili;
- serie e parallelo coerenti con il nome;
- massa totale;
- rapporto spinta/peso;
- corrente di hovering sotto il limite della batteria.

## 8. Banco prova e test di riferimento

Riprendiamo l'idea `BatteryEtalon` e la estendiamo. Per ogni preset si definiscono valori attesi e tolleranze:

| Grandezza | Esempio di obiettivo, da tarare |
|---|---|
| Peso al decollo | ± 1% dalla somma dei componenti |
| Gas di hovering | es. 45–55% per un 7" carico |
| Corrente di hovering | coerente con i dati di motore ed elica |
| Autonomia in hovering e in crociera | es. 12–20 min per un 7" Li-ion carico |
| Velocità massima in piano | per famiglia |
| Tempo 0–100 km/h, velocità di salita | per famiglia |
| Calo di tensione a −15 °C | rispetto a +20 °C |

Il **banco prova virtuale** fa volare ogni preset in modo automatico (hovering, salita, crociera, flip) e confronta i risultati con gli obiettivi. Va eseguito a ogni modifica dei dati e a ogni build. Lo stesso banco, in gioco, diventa uno strumento d'officina per il giocatore: mostra spinta/peso, autonomia stimata e curve.

**Registro di volo "blackbox"**:
- registra a 1 kHz giroscopio, comandi, uscite PID, giri dei motori, tensione, corrente e temperature;
- è esportabile in CSV e consultabile con un visualizzatore in gioco;
- serve a tarare, a fare debug e al giocatore che vuole regolare i PID.

## 9. Piano di implementazione

Stato: **fasi 1–6 completate** (fasi 1–2 il 2026-11-25, fasi 3–6 il 2026-11-26; codice in `sim/`, 69 test superati, banco prova funzionante; vedi `sim/README.md`). Nella fase 1 è stato anticipato l'I-term relax, necessario a evitare picchi del 50% sui gradini di rollio. Nella fase 2 il contatto col suolo è diventato a più punti; i droni con carico appeso richiedono gambe più lunghe del carico. Nella fase 3 la zona dell'anello vorticoso ha un innesco graduale (nulla in hovering, piena da una discesa di 0,3 v_h); per un 7" da 2,1 kg v_h ≈ 9 m/s, quindi il propwash è massimo scendendo verso i 7 m/s. Nella fase 4 la tensione del bus è risolta in modo implicito (con la batteria fredda il calcolo esplicito oscillava); la soglia di brownout è 1,4 V/cella (cedimento del regolatore 5 V); con i motori in rotazione la loro forza controelettromotrice sostiene il bus, per cui il brownout avviene soprattutto al decollo con pacco gelato o usurato. In aria ferma un pacco Li-ion freddo si scalda da solo in hovering e perde poca autonomia; l'effetto più evidente del freddo è il calo di tensione e di spinta a gas pieno. Nella fase 5 i sensori sono realistici di default; giroscopio e accelerometro hanno solo i residui dopo la calibrazione. Il filtro di Mahony senza GPS lascia derivare l'orizzonte durante le accelerazioni laterali (effetto reale); con il GPS si compensa solo la componente orizzontale dell'accelerazione, perché la velocità verticale del GPS è troppo rumorosa. Il contatto col suolo richiede uno smorzamento laterale ≤ 150 N·s/m, altrimenti oscilla con baricentri alti. Fra QUOTA e POSIZIONE il riferimento di quota si conserva. Nella fase 6 i danni dipendono dalla velocità d'impatto del punto che tocca (innocuo fino a 2 m/s, lieve fino a 5, distruzione oltre 14) e dalla parte colpita; il colpo d'elica si calcola dal punto più basso del disco; i danni restano fra le sortite fino alla riparazione e generano eventi per statistiche e achievements. L'usura dei cuscinetti aumenta solo la parte meccanica della corrente a vuoto.

| Fase | Contenuto | Verifica |
|---|---|---|
| 1 | Nucleo: corpo rigido, motore, elica, batteria semplice, mixer, ACRO | test unitari; hovering stabile; gas di hovering atteso |
| 2 | Controllore di volo completo (rates, PID, filtri, modalità, failsafe) | risposta ai gradini; flip senza rimbalzi |
| 3 | Aerodinamica avanzata (forza H, portanza traslazionale, effetto suolo, propwash, vento) | confronto con valori di riferimento; prove di discesa verticale |
| 4 | Batteria completa e termica | scarica a +20 °C e −15 °C; VTX a terra |
| 5 | Sensori, GPS e interfaccia con la guerra elettronica | disturbo GPS che disattiva POSIZIONE |
| 6 | Urti e danni parziali, modalità tartaruga | prove d'urto calibrate |
| 7 | Integrazione Unreal, comandi (gamepad e radiocomando), telecamera | prove con TRUST GXT 542 e un radiocomando |
| 8 | Banco prova, blackbox, validazione dati | tutti i preset entro le tolleranze |

## 10. Decisioni (approvate)
1. Frequenza di simulazione: **1 kHz**.
2. PID e rates **in scala Betaflight**.
3. **Danni parziali** dei componenti.
4. Gas del gamepad con **frizione software** (centro = hovering).
