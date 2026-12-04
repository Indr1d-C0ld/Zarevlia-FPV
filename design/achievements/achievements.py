"""Catalogo achievements Zarevlia FPV (genera achievements.csv). Dipende da statistiche.py.

Tre famiglie:
  1. SERIE a livelli su una statistica di carriera (I–V)
  2. SERIE PER DIMENSIONE (stessa statistica ripartita: per classe di bersaglio, per famiglia di drone, per località)
  3. UNICI: imprese, situazioni, abilità, regole d'ingaggio, ambiente, officina, nascosti

Linguaggio delle condizioni (interpretato dal sottosistema achievements):
  C(stat)            valore di carriera          S(stat) / M(stat)  valore nella sortita / missione
  [dim=valore,...]   filtro su una dimensione    evento(Tag) [...]   evento di gioco con contesto
  &, |, >=, <=, ==   operatori                   nessun_assist      la sortita/missione non usa aiuti (batteria infinita, pausa tattica, ecc.)
"""
import csv, sys
from statistiche import STATS

STAT_IDS = {s[0] for s in STATS}
ROMAN = ['I', 'II', 'III', 'IV', 'V']
TIER_POINTS = [5, 10, 20, 40, 80]
TIER_RARITY = ['comune', 'non comune', 'raro', 'epico', 'leggendario']

def fmt(v, unit, lang):
    if unit == 's':
        h = v / 3600
        return (f'{h:g} ore' if lang == 'it' else f'{h:g} hours') if h >= 1 else (f'{v/60:g} minuti' if lang == 'it' else f'{v/60:g} minutes')
    if unit == 'm' and v >= 1000:
        return f'{v/1000:g} km'
    sep = '.' if lang == 'it' else ','
    s = f'{v:,}'.replace(',', sep) if isinstance(v, int) else f'{v:g}'
    return f'{s} {unit}'.strip() if unit else s

# ---------------------------------------------------------------- 1. SERIE A LIVELLI
# (serie, stat, soglie I..V, titolo_it, titolo_en, desc_it, desc_en)  {n} = soglia formattata
SERIES = [
 ('Volo.Ore','Stat.Flight.Time',[3600,36000,180000,360000,1800000],'Ore di volo','Flight Hours','Accumula {n} di volo.','Log {n} of flight.'),
 ('Volo.Distanza','Stat.Flight.Distance',[10000,100000,1000000,5000000,20000000],'Chilometri d\'aria','Air Miles','Percorri {n} in volo.','Fly {n}.'),
 ('Volo.Decolli','Stat.Flight.Takeoffs',[10,100,500,2000,10000],'Pronto al decollo','Cleared for Takeoff','Effettua {n} decolli.','Make {n} takeoffs.'),
 ('Volo.Atterraggi','Stat.Flight.Landings',[10,100,500,2000,5000],'Ritorno a casa','Coming Home','Atterra integro {n} volte.','Land intact {n} times.'),
 ('Volo.Precisione','Stat.Flight.PrecisionLandings',[5,50,200,1000,3000],'Sul bersaglio','On the Mark','Esegui {n} atterraggi di precisione.','Make {n} precision landings.'),
 ('Volo.Radente','Stat.Flight.LowLevelTime',[600,3600,18000,54000,180000],'Raso terra','Nap of the Earth','Vola radente per {n}.','Fly nap-of-the-earth for {n}.'),
 ('Volo.Acrobazie','Stat.Flight.Flips',[50,500,2500,10000,50000],'Freestyle','Freestyle','Esegui {n} flip e roll.','Perform {n} flips and rolls.'),
 ('Volo.Varchi','Stat.Flight.Gaps',[10,100,500,2000,10000],'Filo d\'aria','Threading the Needle','Supera {n} passaggi stretti.','Clear {n} tight gaps.'),
 ('Volo.Notte','Stat.Flight.NightTime',[1800,18000,72000,180000,540000],'Gufo','Night Owl','Vola di notte per {n}.','Fly at night for {n}.'),
 ('Volo.Nebbia','Stat.Flight.FogTime',[600,7200,36000,108000,360000],'Visibilità zero','Zero Visibility','Vola nella nebbia per {n}.','Fly in fog for {n}.'),
 ('Volo.Vento','Stat.Flight.WindTime',[600,7200,36000,108000,360000],'Vento di steppa','Steppe Wind','Vola con vento forte per {n}.','Fly in high wind for {n}.'),
 ('Volo.Gelo','Stat.Flight.FrostTime',[600,7200,36000,108000,360000],'Inverno lungo','Long Winter','Vola sotto i -10 °C per {n}.','Fly below -10 °C for {n}.'),
 ('Volo.Sortite','Stat.Flight.Sorties',[25,250,1000,5000,20000],'Al lavoro','On Duty','Completa {n} sortite.','Complete {n} sorties.'),
 ('Energia.Carica','Stat.Power.ConsumedMah',[100000,1000000,10000000,50000000,200000000],'Fame di corrente','Power Hungry','Consuma {n} di carica.','Use {n} of charge.'),
 ('Energia.Cambi','Stat.Power.BatterySwaps',[25,250,1000,5000,20000],'Cambio rapido','Hot Swap','Sostituisci {n} batterie fra un volo e l\'altro.','Swap {n} batteries between flights.'),
 ('Energia.Riserva','Stat.Power.LowBatteryReturns',[5,50,200,1000,3000],'Sul filo della riserva','Running on Fumes','Rientra alla base in riserva {n} volte.','Return to base on reserve {n} times.'),
 ('Collegamento.Disturbo','Stat.Link.JammedTime',[600,7200,36000,108000,360000],'Nel rumore','In the Noise','Vola dentro un campo di disturbo per {n}.','Fly inside a jamming field for {n}.'),
 ('Collegamento.Recuperi','Stat.Link.SignalRecoveries',[5,50,250,1000,5000],'Di nuovo in linea','Back Online','Recupera {n} collegamenti persi.','Recover {n} lost links.'),
 ('Collegamento.Canali','Stat.Link.ChannelHops',[10,100,500,2500,10000],'Salto di frequenza','Frequency Hopper','Cambia canale per evitare il disturbo {n} volte.','Change channel to evade jamming {n} times.'),
 ('Collegamento.Fibra','Stat.Link.FiberLength',[10000,100000,1000000,5000000,20000000],'Filo d\'Arianna','Ariadne\'s Thread','Srotola {n} di fibra ottica.','Pay out {n} of optical fiber.'),
 ('Collegamento.Ripetitore','Stat.Link.RelayTime',[600,7200,36000,108000,360000],'Ponte radio','Radio Bridge','Vola tramite ripetitore aereo per {n}.','Fly through an airborne relay for {n}.'),
 ('Collegamento.AntiGE','Stat.Link.EWNeutralized',[1,10,50,200,1000],'Silenzio radio','Radio Silence','Neutralizza {n} sistemi di disturbo nemici.','Neutralize {n} enemy jamming systems.'),
 ('Combattimento.Colpi','Stat.Combat.Hits',[10,100,1000,5000,20000],'A segno','On Target','Metti a segno {n} colpi.','Score {n} hits.'),
 ('Combattimento.Distrutti','Stat.Combat.Destroyed',[10,100,500,2500,10000],'Linea di fuoco','Line of Fire','Distruggi {n} bersagli.','Destroy {n} targets.'),
 ('Combattimento.Immobilizzati','Stat.Combat.Disabled',[10,100,500,2000,5000],'Fermo macchina','Mobility Kill','Immobilizza {n} mezzi.','Disable {n} vehicles.'),
 ('Combattimento.Critici','Stat.Combat.CriticalHits',[10,100,500,2000,10000],'Punto debole','Weak Spot','Metti a segno {n} colpi critici.','Score {n} critical hits.'),
 ('Combattimento.Movimento','Stat.Combat.MovingHits',[10,100,500,2000,10000],'Anticipo','Leading the Target','Colpisci {n} bersagli in movimento.','Hit {n} moving targets.'),
 ('Combattimento.AltoValore','Stat.Combat.HighValue',[1,10,50,250,1000],'Bersaglio grosso','Big Game','Distruggi {n} bersagli ad alto valore.','Destroy {n} high-value targets.'),
 ('Combattimento.SquadreDroni','Stat.Combat.DroneTeams',[1,10,50,250,1000],'Caccia all\'operatore','Counter-Drone Hunt','Neutralizza {n} postazioni droni nemiche.','Neutralize {n} enemy drone-operator positions.'),
 ('Combattimento.Intercettazioni','Stat.Combat.Intercepts',[1,25,100,500,2000],'Cielo chiuso','Closed Sky','Abbatti {n} droni nemici in volo.','Shoot down {n} enemy drones in flight.'),
 ('Combattimento.Griglie','Stat.Combat.CagePenetrations',[1,25,100,500,2000],'Oltre la griglia','Through the Cage','Supera {n} griglie o reti anti-drone.','Defeat {n} anti-drone cages or nets.'),
 ('Combattimento.Valore','Stat.Combat.ValueDestroyed',[1000000,10000000,100000000,1000000000,5000000000],'Bilancio di guerra','War Ledger','Distruggi mezzi nemici per {n}.','Destroy enemy assets worth {n}.'),
 ('Ricognizione.Avvistamenti','Stat.Recon.TargetsSpotted',[10,100,500,2500,10000],'Occhio nel cielo','Eye in the Sky','Individua {n} bersagli.','Spot {n} targets.'),
 ('Ricognizione.Artiglieria','Stat.Recon.ArtilleryAdjusted',[5,50,250,1000,5000],'Osservatore avanzato','Forward Observer','Correggi {n} tiri di artiglieria andati a segno.','Adjust {n} artillery missions onto target.'),
 ('Ricognizione.Area','Stat.Recon.AreaSurveyed',[10,100,1000,5000,25000],'Cartografo','Cartographer','Ricognisci {n}.','Survey {n}.'),
 ('Ricognizione.Termica','Stat.Recon.ThermalSpots',[10,100,500,2500,10000],'Firma termica','Heat Signature','Individua {n} bersagli con la termocamera.','Detect {n} targets with the thermal camera.'),
 ('Ricognizione.Ordigni','Stat.Recon.MinesSpotted',[5,50,250,1000,5000],'Amico del genio','Engineers\' Friend','Segnala {n} ordigni.','Report {n} mines or explosives.'),
 ('Ricognizione.Scorta','Stat.Recon.EscortTime',[600,7200,36000,108000,360000],'Angelo custode','Guardian Angel','Sorveglia unità amiche in movimento per {n}.','Watch over friendly units on the move for {n}.'),
 ('ROE.Identificazioni','Stat.ROE.PositiveIDs',[25,250,1000,5000,20000],'Identificazione positiva','Positive ID','Identifica correttamente {n} bersagli prima di attaccare.','Correctly identify {n} targets before striking.'),
 ('ROE.Annullati','Stat.ROE.HoldFire',[1,10,50,200,1000],'Cessate il fuoco','Hold Fire','Annulla {n} attacchi per tutelare civili o per identificazione incerta.','Abort {n} strikes to protect civilians or because of uncertain identification.'),
 ('ROE.Pulite','Stat.ROE.CleanMissionStreak',[5,25,100,250,500],'Mani pulite','Clean Hands','Completa {n} missioni consecutive senza violazioni.','Complete {n} missions in a row without violations.'),
 ('ROE.Rese','Stat.ROE.Surrenders',[1,10,50,200,500],'Prigioniero','Taken Alive','Guida {n} nemici che si arrendono verso le linee amiche.','Guide {n} surrendering enemies to friendly lines.'),
 ('Perdite.Sopravvivenza','Stat.Loss.SurvivalStreak',[10,50,200,500,1000],'Torna sempre','Always Comes Back','Fai rientrare integro un drone riutilizzabile per {n} sortite consecutive.','Bring a reusable drone back intact for {n} sorties in a row.'),
 ('Missioni.Completate','Stat.Mission.Completed',[5,50,250,1000,3000],'Missione compiuta','Mission Accomplished','Completa {n} missioni.','Complete {n} missions.'),
 ('Missioni.Secondari','Stat.Mission.SecondaryObjectives',[10,100,500,2000,5000],'Oltre il dovuto','Above and Beyond','Completa {n} obiettivi secondari.','Complete {n} secondary objectives.'),
 ('Missioni.Perfette','Stat.Mission.PerfectRuns',[1,10,50,200,500],'Perfezione','Flawless','Completa {n} missioni perfette.','Complete {n} perfect missions.'),
 ('Missioni.Serie','Stat.Mission.SuccessStreak',[5,15,40,100,250],'Inarrestabile','Unstoppable','Completa {n} missioni consecutive.','Complete {n} missions in a row.'),
 ('Missioni.Ondate','Stat.Mission.DefenseWaves',[10,100,500,2000,5000],'La linea tiene','The Line Holds','Respingi {n} ondate nemiche.','Repel {n} enemy waves.'),
 ('Carriera.Giorni','Stat.Career.Days',[7,30,100,250,500],'Servizio attivo','Active Duty','Gioca in {n} giorni diversi.','Play on {n} different days.'),
 ('Addestramento.Porte','Stat.Training.Gates',[100,1000,5000,20000,100000],'Percorso netto','Clean Run','Supera {n} porte di percorso.','Clear {n} course gates.'),
 ('Addestramento.Giri','Stat.Training.Laps',[25,250,1000,5000,20000],'Circuito','Circuit','Completa {n} giri.','Complete {n} laps.'),
 ('Addestramento.Vittorie','Stat.Training.RaceWins',[1,10,50,250,1000],'Primo al traguardo','First Past the Gate','Vinci {n} gare.','Win {n} races.'),
 ('Officina.Configurazioni','Stat.Workshop.PresetsBuilt',[1,10,50,200,500],'Banco di lavoro','Workbench','Crea {n} configurazioni di drone.','Create {n} drone builds.'),
 ('Officina.PID','Stat.Workshop.PIDTunes',[1,10,50,200,1000],'Messa a punto','Fine Tuning','Prova in volo {n} regolazioni PID.','Flight-test {n} PID tunes.'),
 ('Hardware.Radiocomando','Stat.Hardware.RCTime',[3600,36000,180000,360000,1800000],'Pollici veri','Real Sticks','Vola con un radiocomando reale per {n}.','Fly with a real RC transmitter for {n}.'),
 ('Combattimento.Attacchi','Stat.Strike.Hits',[5,50,250,1000,5000],'Di muso','Nose First','Metti a segno {n} attacchi con la carica d\'urto.','Land {n} strikes with the impact charge.'),
 ('Combattimento.Campate','Stat.Structure.BaysDown',[10,100,500,2500,10000],'Demolitore','Wrecker','Abbatti {n} campate di strutture autorizzate.','Bring down {n} bays of authorized structures.'),
 ('Combattimento.Convogli','Stat.Convoy.Halted',[5,50,250,1000,5000],'Strada chiusa','Column Stopped','Ferma {n} volte una colonna nemica.','Halt an enemy column {n} times.'),
 ('Combattimento.Incendi','Stat.Combat.Fires',[5,50,250,1000,3000],'Fiammata','Flare-Up','Fai prendere fuoco a {n} mezzi nemici.','Set {n} enemy vehicles on fire.'),
]

# ---------------------------------------------------------------- 2. SERIE PER DIMENSIONE
CLASSES = [  # codice, oggetto_it, oggetto_en, titolo_it, titolo_en (classi bersaglio Melchior)
 ('CC','carri armati','tanks','Cacciacarri','Tank Hunter'),('VCI','veicoli da combattimento della fanteria','infantry fighting vehicles','Cingoli fermi','Tracks Stopped'),
 ('VTT','trasporti truppe','troop carriers','Blindati fermi','Carrier Hunter'),('VTL','veicoli tattici leggeri','light tactical vehicles','Strade chiuse','Road Closed'),
 ('AUT','autocarri','trucks','Logistica interrotta','Supply Cut'),('OBS','pezzi d\'artiglieria','artillery pieces','Cannoni muti','Silent Guns'),
 ('MRT','mortai','mortars','Tubi spenti','Mortar Hunter'),('LRM','lanciarazzi multipli','rocket launchers','Niente salve','No More Salvos'),
 ('DAC','sistemi di difesa aerea','air-defence systems','Cielo aperto','Open Sky'),('GE','sistemi di guerra elettronica','electronic-warfare systems','Frequenze libere','Clear Frequencies'),
 ('SOR','sistemi di sorveglianza','surveillance systems','Occhi spenti','Lights Out'),('IMB','imbarcazioni','boats','Acque calme','Calm Waters'),
 ('UGV','veicoli terrestri senza pilota','ground robots','Robot fermi','Robot Stop'),('FORT','posizioni fortificate','fortified positions','Breccia','Breach'),
 ('DEP','depositi','depots','Polveriera','Powder Keg'),
]
CLASS_TIERS = [(1,'I',5),(10,'II',15),(50,'III',40)]
DRONES = [('Vespra','Vespra'),('Vespra-F','Vespra-F'),('Calabra','Calabra'),('Notturna','Notturna'),('Ventrix','Ventrix'),('Spekk','Spekk'),('Albatra-M','Albatra-M'),('Kivra-LM','Kivra-LM')]
DRONE_TIERS = [(3600,'I',5),(36000,'II',15),(180000,'III',40)]
MAPS = [('Nyvalivka','Nyvalivka'),('Hlyboryne','Hlyboryne'),('Kostenhorod','Kostenhorod'),('Lavryshopil','Lavryshopil'),('Pidborivka','Pidborivka'),
        ('Zvenyhivtsi','Zvenyhivtsi'),('Ostylka','Ostylka'),('Prystynopil','Prystynopil'),('Dovzhanyn','Dovzhanyn'),('Mokrynivka','Mokrynivka'),('Merzlinsk','Merzlinsk')]
SEASONS = [('Estate','Summer','estate'),('Inverno','Winter','inverno'),('Fango','Mud Season','fango'),('Autunno','Autumn','autunno')]

# ---------------------------------------------------------------- 3. UNICI
# (id, categoria, punti, nascosto, condizione, titolo_it, titolo_en, desc_it, desc_en, ricompensa)
U = [
# Primi passi
('Inizio.PrimoArmamento','Primi passi',5,0,'C(Stat.Flight.Arms)>=1','Contatto','Armed','Arma i motori per la prima volta.','Arm the motors for the first time.',''),
('Inizio.PrimoVolo','Primi passi',5,0,'C(Stat.Flight.Takeoffs)>=1','Primo volo','First Flight','Decolla per la prima volta.','Take off for the first time.',''),
('Inizio.PrimoAtterraggio','Primi passi',5,0,'C(Stat.Flight.Landings)>=1','Tutto intero','In One Piece','Atterra senza danni per la prima volta.','Land without damage for the first time.',''),
('Inizio.PrimoSchianto','Primi passi',5,0,'C(Stat.Loss.Crashes)>=1','Si impara così','Learning the Hard Way','Distruggi il tuo primo drone in uno schianto.','Wreck your first drone in a crash.',''),
('Inizio.Calibrazione','Primi passi',5,0,'C(Stat.Hardware.Calibrations)>=1','Taratura','Calibrated','Calibra un dispositivo di comando.','Calibrate a control device.',''),
('Inizio.PrimoColpo','Primi passi',10,0,'C(Stat.Combat.Hits)>=1','Battesimo del fuoco','Baptism of Fire','Metti a segno il primo colpo.','Score your first hit.',''),
('Inizio.PrimaMissione','Primi passi',10,0,'C(Stat.Mission.Completed)>=1','Arruolato','Enlisted','Completa la prima missione.','Complete your first mission.',''),
('Inizio.Poligono','Primi passi',15,0,'C(Stat.Training.Courses)>=tutti_i_corsi_base','Abilitato','Qualified','Completa tutti i corsi base del poligono di Merzlinsk.','Complete every basic course at the Merzlinsk range.','Toppa: Abilitazione operatore'),
('Inizio.Acro','Primi passi',10,0,'S(Stat.Flight.AcroTime)>=300 & S(Stat.Loss.Crashes)==0','Senza rotelle','No Training Wheels','Vola 5 minuti in modalità ACRO senza schiantarti.','Fly 5 minutes in ACRO mode without crashing.',''),
# Abilità di volo
('Volo.Velocita120','Abilità di volo',10,0,'S(Stat.Flight.MaxSpeed)>=120','Centoventi','Hundred and Twenty','Supera i 120 km/h.','Exceed 120 km/h.',''),
('Volo.Velocita180','Abilità di volo',25,0,'S(Stat.Flight.MaxSpeed)>=180','Proiettile','Bullet','Supera i 180 km/h.','Exceed 180 km/h.',''),
('Volo.G6','Abilità di volo',15,0,'S(Stat.Flight.MaxG)>=6','Telaio robusto','Hard Frame','Sopporta un\'accelerazione di 6 g senza danni.','Pull 6 g without damage.',''),
('Volo.Quota1000','Abilità di volo',15,0,'S(Stat.Flight.MaxAltitude)>=1000','Mille metri','Thousand Metres','Sali a 1.000 m sopra il punto di decollo.','Climb 1,000 m above the takeoff point.',''),
('Volo.Lontano10','Abilità di volo',20,0,'S(Stat.Flight.MaxRange)>=10000','Lungo raggio','Long Range','Allontanati 10 km dalla stazione di controllo.','Fly 10 km from the ground station.',''),
('Volo.Lontano20','Abilità di volo',40,0,'S(Stat.Flight.MaxRange)>=20000','Oltre l\'orizzonte','Beyond the Horizon','Allontanati 20 km dalla stazione di controllo.','Fly 20 km from the ground station.',''),
('Volo.Finestra','Abilità di volo',15,0,'evento(Flight.GapPass)[apertura=finestra,velocita>=60]','Dalla finestra','Through the Window','Entra in un edificio da una finestra a oltre 60 km/h.','Enter a building through a window above 60 km/h.',''),
('Volo.Ponte','Abilità di volo',15,0,'evento(Flight.GapPass)[apertura=ponte]','Sotto il ponte','Under the Bridge','Passa sotto un ponte sul fiume Severlyna.','Fly under a bridge over the Severlyna river.',''),
('Volo.Filari','Abilità di volo',20,0,'S(Stat.Flight.LowLevelTime)>=120 & S(Stat.Loss.PropStrikes)==0 [mappa=Nyvalivka]','Lungo i filari','Along the Treeline','Vola radente per 2 minuti lungo i filari di Nyvalivka senza toccare un ramo.','Fly nap-of-the-earth for 2 minutes along the Nyvalivka treelines without touching a branch.',''),
('Volo.Stazionario','Abilità di volo',15,0,'evento(Flight.StableHover)[durata>=60,vento>=8]','Inchiodato','Nailed It','Resta in stazionario per 60 secondi con vento oltre 8 m/s.','Hold a hover for 60 seconds in wind above 8 m/s.',''),
('Volo.Precisione10','Abilità di volo',20,0,'M(Stat.Flight.PrecisionLandings)>=10','Dieci su dieci','Ten for Ten','Esegui 10 atterraggi di precisione nella stessa missione.','Make 10 precision landings in one mission.',''),
('Volo.TuttiModi','Abilità di volo',10,0,'C(Stat.Flight.Time)[modalita=ACRO]>=600 & C(Stat.Flight.Time)[modalita=ANGOLO]>=600 & C(Stat.Flight.Time)[modalita=QUOTA]>=600 & C(Stat.Flight.Time)[modalita=LOITER]>=600','Tutti i modi','Every Mode','Vola almeno 10 minuti in ciascuna modalità di volo.','Fly at least 10 minutes in each flight mode.',''),
('Volo.Tuffo','Abilità di volo',20,0,'evento(Flight.PowerLoopRecovery)[quota_min<=2]','Richiamata','Pull Out','Esci da una picchiata a meno di 2 m dal suolo.','Pull out of a dive less than 2 m above the ground.',''),
# Energia
('Energia.UltimoVolt','Energia',20,0,'evento(Flight.Landed)[carica<=5]','L\'ultimo volt','Last Volt','Atterra integro con meno del 5% di carica.','Land intact with less than 5% charge.',''),
('Energia.Efficiente','Energia',20,0,'S(Stat.Power.EfficiencyBest)>=5','Risparmio','Economy Run','Percorri almeno 5 m per ogni mAh in una sortita.','Fly at least 5 m per mAh in one sortie.',''),
('Energia.Surriscaldato','Energia',5,0,'C(Stat.Power.MotorOverheats)>=1','Odore di bruciato','Smells Like Burning','Surriscalda un motore.','Overheat a motor.',''),
('Energia.Sorgente','Energia',15,0,'S(Stat.Power.MaxCurrent)>=150 & S(Stat.Loss.Crashes)==0 & S(Stat.Loss.Expended)==0','Corrente di spunto','Peak Draw','Assorbi oltre 150 A e rientra integro.','Draw over 150 A and come back intact.',''),
('Energia.Gelo','Energia',20,0,'evento(Flight.Landed)[temperatura_aria<=-15,carica>=20]','Batteria al caldo','Kept Warm','Completa un volo a -15 °C e rientra con almeno il 20% di carica.','Complete a flight at -15 °C and land with at least 20% charge.',''),
# Collegamento e guerra elettronica
('Collegamento.Fibra10','Collegamento',25,0,'S(Stat.Link.FiberLength)>=10000 & S(Stat.Combat.Hits)>=1','Dieci chilometri di filo','Ten Kilometres of Line','Colpisci un bersaglio dopo aver srotolato 10 km di fibra.','Hit a target after paying out 10 km of fiber.',''),
('Collegamento.FibraIntatta','Collegamento',20,0,'M(Stat.Link.FiberBreaks)==0 & M(Stat.Link.FiberLength)>=20000','Nessun nodo','No Snags','Srotola 20 km di fibra in una missione senza rotture.','Pay out 20 km of fiber in one mission without a break.',''),
('Collegamento.SottoCupola','Collegamento',25,0,'S(Stat.Link.JammedTime)>=60 & S(Stat.Combat.Hits)>=1 [collegamento=RF]','Sotto la cupola','Under the Dome','Colpisci un bersaglio in RF dopo un minuto dentro un disturbo a cupola.','Hit a target on RF after a minute inside a dome jammer.',''),
('Collegamento.Ciecamente','Collegamento',30,1,'evento(Combat.Hit)[video=perso,secondi_senza_video>=2]','A memoria','From Memory','Colpisci un bersaglio dopo aver perso il video per almeno 2 secondi.','Hit a target after losing video for at least 2 seconds.',''),
('Collegamento.Ritorno','Collegamento',15,0,'evento(Link.Recovered)[durata_perdita>=5] & S(Stat.Loss.Crashes)==0 & S(Stat.Loss.Expended)==0','Riacquisito','Reacquired','Recupera un collegamento perso per oltre 5 secondi e rientra integro.','Recover a link lost for over 5 seconds and come back intact.',''),
('Collegamento.Madre','Collegamento',25,0,'evento(Combat.Hit)[lanciato_da=Albatra-M]','Nido volante','Flying Nest','Colpisci un bersaglio con un FPV rilanciato da un Albatra-M.','Hit a target with an FPV launched from an Albatra-M.',''),
('Collegamento.AntennaGiusta','Collegamento',15,0,'evento(Link.AntennaSwitch)[guadagno_segnale_db>=6]','Antenna giusta','Right Antenna','Guadagna almeno 6 dB cambiando antenna o orientamento della stazione.','Gain at least 6 dB by changing antenna or ground-station orientation.',''),
# Combattimento
('Combattimento.Doppietta','Combattimento',15,0,'S(Stat.Combat.MultiKillBest)>=2','Doppietta','Double','Neutralizza due bersagli con un solo colpo.','Neutralize two targets with one strike.',''),
('Combattimento.Tripletta','Combattimento',30,0,'S(Stat.Combat.MultiKillBest)>=3','Tripletta','Triple','Neutralizza tre bersagli con un solo colpo.','Neutralize three targets with one strike.',''),
('Combattimento.Tetto','Combattimento',20,0,'evento(Combat.Hit)[classe=CC,zona=tetto_torretta]','Dall\'alto','Top Attack','Colpisci un carro sul tetto della torretta.','Hit a tank on the turret roof.',''),
('Combattimento.VanoMotore','Combattimento',15,0,'evento(Combat.Hit)[classe=CC,zona=vano_motore,esito=immobilizzato]','Vano motore','Engine Deck','Immobilizza un carro colpendo il vano motore.','Disable a tank through the engine deck.',''),
('Combattimento.Colonna','Combattimento',30,0,'M(Stat.Combat.Destroyed)[classe=AUT]>=5','Colonna fermata','Convoy Halted','Distruggi 5 autocarri della stessa colonna in una missione.','Destroy 5 trucks from the same convoy in one mission.',''),
('Combattimento.Precisione90','Combattimento',30,0,'M(Stat.Combat.Accuracy)>=90 & M(Stat.Combat.Releases)>=10','Chirurgico','Surgical','Supera il 90% di precisione con almeno 10 sganci in una missione.','Exceed 90% accuracy with at least 10 releases in one mission.',''),
('Combattimento.Lontano','Combattimento',25,0,'S(Stat.Combat.LongestStrike)>=15000','Braccio lungo','Long Arm','Colpisci un bersaglio a 15 km dalla stazione di controllo.','Hit a target 15 km from the ground station.',''),
('Combattimento.LRMinMovimento','Combattimento',30,0,'evento(Combat.Destroyed)[classe=LRM,fase=riposizionamento]','Spara e sposta','Shoot and Scoot','Distruggi un lanciarazzi mentre si sposta dopo aver sparato.','Destroy a rocket launcher while it relocates after firing.',''),
('Combattimento.DACsenzaPerdite','Combattimento',40,0,'M(Stat.Combat.Destroyed)[classe=DAC]>=1 & M(Stat.Loss.ShotDown)==0','Ombrello chiuso','Umbrella Folded','Distruggi una difesa aerea senza perdere droni abbattuti.','Destroy an air-defence system without losing a drone to enemy fire.',''),
('Combattimento.Barchino','Combattimento',20,0,'evento(Combat.Destroyed)[classe=IMB,velocita_bersaglio>=30]','Onda lunga','Long Wake','Distruggi un\'imbarcazione che naviga a oltre 30 km/h.','Destroy a boat moving faster than 30 km/h.',''),
('Combattimento.Intercettore','Combattimento',25,0,'evento(Combat.Intercept)[bersaglio=Mavella,luce=notte]','Caccia notturna','Night Hunter','Intercetta un bombardiere pesante nemico di notte.','Intercept an enemy heavy bomber drone at night.',''),
('Combattimento.Ricognitore','Combattimento',20,0,'evento(Combat.Intercept)[bersaglio=Seren-R]','Occhi chiusi','Blinded','Abbatti un drone da ricognizione nemico ad ala fissa.','Shoot down an enemy fixed-wing recon drone.',''),
('Combattimento.LungoRaggio','Combattimento',30,0,'M(Stat.Combat.Intercepts)[classe=Corvell-L]>=3','Retrovie protette','Rear Secured','Intercetta 3 droni d\'attacco a lungo raggio in una missione.','Intercept 3 long-range strike drones in one mission.',''),
('Combattimento.Duello','Combattimento',30,1,'evento(Combat.Intercept)[bersaglio=Lirra,bersaglio_stava_attaccando=sì]','Duello','Dogfight','Abbatti un FPV nemico mentre attacca una posizione amica.','Shoot down an enemy FPV while it attacks a friendly position.',''),
('Combattimento.Squadra','Combattimento',25,0,'evento(Combat.Destroyed)[classe=FORT,ruolo=postazione_droni]','Antenna spenta','Antenna Down','Distruggi una postazione di pilotaggio nemica individuata seguendo il suo segnale.','Destroy an enemy drone-control position found by tracing its signal.',''),
('Combattimento.Valore10M','Combattimento',20,0,'M(Stat.Combat.ValueDestroyed)>=10000000','Giornata costosa','Expensive Day','Distruggi mezzi per 10 milioni di crediti in una missione.','Destroy 10 million credits of assets in one mission.',''),
# Regole d'ingaggio
('ROE.PrimaID','Regole d\'ingaggio',5,0,'C(Stat.ROE.PositiveIDs)>=1','Prima di sparare','Before You Shoot','Identifica un bersaglio prima di attaccarlo.','Identify a target before striking it.',''),
('ROE.Ospedale','Regole d\'ingaggio',25,0,'evento(ROE.HoldFire)[motivo=civili_vicini,bersaglio_alto_valore=sì]','Il prezzo giusto','The Right Price','Rinuncia a un bersaglio di alto valore perché troppo vicino a civili.','Give up a high-value target because it is too close to civilians.',''),
('ROE.Osservatori','Regole d\'ingaggio',20,0,'M(Stat.Combat.Destroyed)>=10 & M(Stat.ROE.Violations)==0 [mappa_con_MOI=sì]','Sotto gli occhi del mondo','Under Watch','Distruggi 10 bersagli in una missione con osservatori MOI presenti, senza violazioni.','Destroy 10 targets in a mission with MOI observers present, without violations.',''),
('ROE.Resa','Regole d\'ingaggio',15,0,'C(Stat.ROE.Surrenders)>=1','Mani in alto','Hands Up','Accetta la resa di un nemico invece di colpirlo.','Accept an enemy\'s surrender instead of striking.',''),
('ROE.Campagna','Regole d\'ingaggio',60,0,'campagna_completata & C(Stat.ROE.Violations)[campagna]==0','Onore al reparto','Unit Honour','Completa la campagna senza alcuna violazione delle regole d\'ingaggio.','Complete the campaign without a single rules-of-engagement violation.','Toppa: Onore al reparto'),
('ROE.Convoglio','Regole d\'ingaggio',20,0,'evento(Mission.Completed)[scorta_umanitaria=sì,danni_convoglio=0]','Corridoio sicuro','Safe Corridor','Scorta dall\'alto un convoglio umanitario fino a destinazione senza danni.','Escort a humanitarian convoy to its destination from above without damage.',''),
# Ricognizione
('Ricognizione.Mimetizzato','Ricognizione',20,0,'evento(Recon.Spotted)[mimetizzato=sì,camera=termica]','Niente sfugge','Nothing Escapes','Individua con la termocamera un mezzo mimetizzato.','Spot a camouflaged vehicle with the thermal camera.',''),
('Ricognizione.Batteria','Ricognizione',25,0,'evento(Recon.Spotted)[classe=OBS] & evento(Combat.Destroyed)[stesso_bersaglio,entro=300s,da=artiglieria]','Controbatteria','Counter-Battery','Individua un pezzo d\'artiglieria e fallo distruggere dalla nostra artiglieria entro 5 minuti.','Spot an artillery piece and have our artillery destroy it within 5 minutes.',''),
('Ricognizione.Mappa','Ricognizione',30,0,'M(Stat.Recon.AreaSurveyed)>=20','Mappa completa','Full Picture','Ricognisci 20 km² in una sola missione.','Survey 20 km² in a single mission.',''),
('Ricognizione.Persistente','Ricognizione',25,0,'S(Stat.Flight.Time)[drone=Spekk]>=5400','Sentinella','Sentinel','Resta in volo con uno Spekk per 90 minuti.','Stay airborne in a Spekk for 90 minutes.',''),
# Missioni e campagna
('Missioni.Difficile','Missioni',30,0,'C(Stat.Mission.Completed)[difficolta=veterano]>=1','Veterano','Veteran','Completa una missione a difficoltà Veterano.','Complete a mission on Veteran difficulty.',''),
('Missioni.Realistico','Missioni',50,0,'C(Stat.Mission.Completed)[difficolta=realistico]>=10','Senza sconti','No Discounts','Completa 10 missioni a difficoltà Realistica.','Complete 10 missions on Realistic difficulty.','Livrea: Grafite opaca'),
('Missioni.Capitolo1','Missioni',20,0,'C(Stat.Mission.CampaignChapters)>=1','Primo capitolo','Chapter One','Completa il primo capitolo della campagna.','Complete the first campaign chapter.',''),
('Missioni.Campagna','Missioni',80,0,'campagna_completata','Fronte di Zarevlia','Zarevlia Front','Completa la campagna.','Complete the campaign.','Toppa: Gruppo Melchior'),
('Missioni.TutteLeMappe','Missioni',40,0,'C(Stat.Mission.Completed)[mappa=*]>=1 per ogni località','Ogni villaggio','Every Village','Completa almeno una missione in ogni località.','Complete at least one mission in every location.',''),
('Missioni.Ultimo','Missioni',30,1,'evento(Mission.Completed)[droni_rimasti=0,ultimo_drone_a_segno=sì]','L\'ultimo','The Last One','Completa una missione con l\'ultimo drone disponibile.','Complete a mission with your last available drone.',''),
('Missioni.Lampo','Missioni',25,0,'evento(Mission.Completed)[tempo<=tempo_obiettivo*0.5]','Lampo','Lightning','Completa una missione in metà del tempo previsto.','Complete a mission in half the expected time.',''),
('Missioni.TutteStagioni','Missioni',40,0,'C(Stat.Mission.Completed)[stagione=*]>=1 per ogni stagione','Quattro stagioni','Four Seasons','Completa una missione in ogni stagione.','Complete a mission in every season.',''),
('Missioni.Assalto','Missioni',30,0,'evento(Mission.Completed)[tipo=assalto_corvane,perdite_alleate=0]','Nessuno indietro','No One Left Behind','Completa un assalto con i reparti Corvane senza perdite alleate.','Complete an assault with Corvane units with no friendly losses.',''),
# Ambiente
('Ambiente.Fango','Ambiente',15,0,'evento(Combat.Destroyed)[bersaglio_impantanato=sì]','Rasputa','Bogged Down','Distruggi un mezzo impantanato nel fango.','Destroy a vehicle stuck in the mud.',''),
('Ambiente.Neve','Ambiente',15,0,'S(Stat.Recon.TargetsSpotted)>=5 [stagione=inverno]','Tracce sulla neve','Tracks in the Snow','Individua 5 bersagli seguendo le tracce sulla neve.','Spot 5 targets by following tracks in the snow.',''),
('Ambiente.Temporale','Ambiente',25,0,'evento(Mission.Completed)[meteo=temporale]','Nella tempesta','Into the Storm','Completa una missione durante un temporale.','Complete a mission during a thunderstorm.',''),
('Ambiente.Alba','Ambiente',10,0,'evento(Flight.Takeoff)[ora=alba] & evento(Flight.Landed)[stessa_sortita]','Alba sulla steppa','Steppe Dawn','Decolla e atterra durante l\'alba.','Take off and land during dawn.',''),
('Ambiente.Diga','Ambiente',20,0,'evento(Flight.GapPass)[luogo=diga_Tavolova]','Sfioratore','Spillway','Vola attraverso lo sfioratore della diga di Tavolova.','Fly through the Tavolova dam spillway.',''),
('Ambiente.Cumulo','Ambiente',15,0,'evento(Flight.Landed)[luogo=cima_cumulo_scorie]','In cima al cumulo','Top of the Heap','Atterra in cima a un cumulo di scorie a Kostenhorod.','Land on top of a slag heap in Kostenhorod.',''),
('Ambiente.Isola','Ambiente',20,0,'evento(Flight.Landed)[luogo=Ostylka,partenza=terraferma]','Traversata','Crossing','Raggiungi l\'isola di Ostylka partendo dalla terraferma e atterra.','Reach Ostylka island from the mainland and land.',''),
# Officina
('Officina.Spinta','Officina',15,0,'evento(Workshop.Saved)[spinta_peso>=8]','Esuberante','Overpowered','Crea una configurazione con rapporto spinta/peso di almeno 8.','Create a build with a thrust-to-weight ratio of at least 8.',''),
('Officina.Pesante','Officina',20,0,'evento(Flight.Landed)[peso_decollo>=4000]','Bestia da soma','Pack Mule','Decolla e atterra con oltre 4 kg di peso al decollo.','Take off and land with over 4 kg takeoff weight.',''),
('Officina.Proprio','Officina',20,0,'C(Stat.Workshop.CustomFlightTime)>=36000','Fatto in casa','Home Built','Vola 10 ore con configurazioni create da te.','Fly 10 hours on builds you created.',''),
('Officina.Catalogo','Officina',40,0,'C(Stat.Workshop.ComponentsUsed)>=tutti','Catalogo completo','Full Catalogue','Monta almeno una volta ogni componente disponibile.','Fit every available component at least once.',''),
('Officina.PIDPerfetto','Officina',20,0,'evento(Workshop.PIDTest)[oscillazioni=0,sovraelongazione<=5]','Tutto liscio','Smooth Operator','Ottieni una risposta PID senza oscillazioni e con sovraelongazione sotto il 5%.','Achieve a PID response with no oscillation and under 5% overshoot.',''),
# Hardware
('Hardware.Radiocomando','Hardware',10,0,'C(Stat.Hardware.RCTime)>=60','Radiocomando vero','The Real Thing','Vola con un radiocomando reale collegato via USB.','Fly with a real RC transmitter connected over USB.',''),
('Hardware.Gamepad','Hardware',5,0,'C(Stat.Hardware.GamepadTime)>=3600','Pad di servizio','Service Pad','Vola un\'ora con il gamepad.','Fly for an hour with the gamepad.',''),
('Hardware.Entrambi','Hardware',15,0,'C(Stat.Hardware.RCTime)>=36000 & C(Stat.Hardware.GamepadTime)>=36000','Ambidestro','Ambidextrous','Vola 10 ore con il gamepad e 10 ore con il radiocomando.','Fly 10 hours on gamepad and 10 hours on a transmitter.',''),
# Nascosti e curiosità (tono leggero, mai derisorio)
('Nascosti.PropriaBomba','Nascosti',5,1,'evento(Loss.SelfDamage)','Distanza di sicurezza','Safe Distance','Fatti danneggiare dal tuo stesso carico.','Get damaged by your own payload.',''),
('Nascosti.Cavo','Nascosti',5,1,'C(Stat.Loss.PowerLines)>=1','Alta tensione','High Voltage','Perdi un drone contro una linea elettrica.','Lose a drone to a power line.',''),
('Nascosti.Uccello','Nascosti',5,1,'evento(Flight.Collision)[oggetto=uccello]','Spazio aereo condiviso','Shared Airspace','Scontrati con un uccello.','Collide with a bird.',''),
('Nascosti.Girasoli','Nascosti',10,1,'S(Stat.Flight.LowLevelTime)>=60 [terreno=girasoli]','Tra i girasoli','Among the Sunflowers','Vola per un minuto fra i girasoli senza toccarli.','Fly for a minute among the sunflowers without touching them.',''),
('Nascosti.Gatto','Nascosti',10,1,'evento(Recon.Spotted)[oggetto=gatto]','Mascotte','Mascot','Trova il gatto del reparto nella base di Hesmovo.','Find the unit cat at Hesmovo base.',''),
('Nascosti.Rientro','Nascosti',15,1,'evento(Flight.Landed)[elica_rotta=sì,carica<=10]','Per un soffio','By a Whisker','Rientra con un\'elica rotta e meno del 10% di carica.','Come back with a broken prop and less than 10% charge.',''),
('Nascosti.Notte365','Nascosti',30,1,'C(Stat.Career.Days)>=365','Un anno al fronte','A Year at the Front','Gioca in 365 giorni diversi.','Play on 365 different days.',''),
# Attacco con la carica d'urto, strutture, convogli (2026-12-04)
('Attacco.Primo','Combattimento',10,0,'C(Stat.Strike.Hits)>=1','Senza ritorno','No Return','Metti a segno un attacco con la carica d\'urto.','Land a strike with the impact charge.',''),
('Attacco.Veloce','Combattimento',20,0,'evento(Strike.Detonated)[a_segno=sì,violazione!=sì,velocita>=120]','A tutta velocità','Flat Out','Metti a segno un attacco arrivando a più di 120 km/h.','Land a strike arriving faster than 120 km/h.',''),
('Attacco.TreSuTre','Combattimento',30,0,'M(Stat.Strike.Accuracy)>=100 & M(Stat.Strike.Attacks)>=3','Tre su tre','Three for Three','Metti a segno tutti gli attacchi di una missione, con almeno tre attacchi.','Land every strike of a mission, with at least three strikes.',''),
('Strutture.Crollo','Combattimento',15,0,'C(Stat.Structure.Collapsed)>=1','Giù tutto','Brought Down','Fai crollare una struttura autorizzata.','Bring an authorized structure to collapse.',''),
('Convogli.Annientato','Combattimento',25,0,'C(Stat.Convoy.Lost)>=1','Nessuno è arrivato','None Arrived','Metti fuori gioco tutti i mezzi di una colonna nemica.','Put every vehicle of an enemy column out of action.',''),
]

def rows():
    out = []
    for (sid, stat, th, tit, ten, dit, den) in SERIES:
        assert stat in STAT_IDS, stat
        unit = next(s[3] for s in STATS if s[0] == stat)
        cat = next(s[1] for s in STATS if s[0] == stat)
        prev = ''
        for i, n in enumerate(th):
            aid = f'Ach.{sid}.{ROMAN[i]}'
            out.append([aid, cat, sid, ROMAN[i], TIER_POINTS[i], TIER_RARITY[i], 0, f'C({stat})>={n}', prev,
                        f'{tit} {ROMAN[i]}', f'{ten} {ROMAN[i]}', dit.format(n=fmt(n, unit, 'it')), den.format(n=fmt(n, unit, 'en')),
                        f'Titolo: {tit}' if i == 4 else ''])
            prev = aid
    for code, it, en, tit, ten in CLASSES:
        prev = ''
        for n, r, p in CLASS_TIERS:
            aid = f'Ach.Classe.{code}.{r}'
            out.append([aid, 'Combattimento', f'Classe.{code}', r, p, ['comune','non comune','raro'][CLASS_TIERS.index((n,r,p))], 0,
                        f'C(Stat.Combat.Destroyed)[classe={code}]>={n}', prev, f'{tit} {r}', f'{ten} {r}',
                        f'Distruggi {fmt(n,"","it")} {it}.', f'Destroy {fmt(n,"","en")} {en}.', ''])
            prev = aid
    for code, name in DRONES:
        prev = ''
        for n, r, p in DRONE_TIERS:
            aid = f'Ach.Drone.{code}.{r}'
            out.append([aid, 'Volo', f'Drone.{code}', r, p, ['comune','non comune','raro'][DRONE_TIERS.index((n,r,p))], 0,
                        f'C(Stat.Flight.Time)[drone={code}]>={n}', prev, f'Pilota {name} {r}', f'{name} Pilot {r}',
                        f'Vola {fmt(n,"s","it")} con un {name}.', f'Fly a {name} for {fmt(n,"s","en")}.',
                        f'Livrea: {name} veterano' if r == 'III' else ''])
            prev = aid
    for code, name in MAPS:
        out.append([f'Ach.Localita.{code}', 'Missioni', 'Localita', '', 10, 'comune', 0,
                    f'C(Stat.Mission.Completed)[mappa={code}]>=5', '', f'Conosco {name}', f'I Know {name}',
                    f'Completa 5 missioni a {name}.', f'Complete 5 missions in {name}.', ''])
    for it, en, key in SEASONS:
        out.append([f'Ach.Stagione.{key}', 'Ambiente', 'Stagione', '', 10, 'comune', 0,
                    f'C(Stat.Flight.Time)[stagione={key}]>=36000', '', f'{it} al fronte', f'{en} at the Front',
                    f'Vola 10 ore in {it.lower()}.' if key != 'fango' else 'Vola 10 ore nella stagione del fango.',
                    f'Fly 10 hours in {en.lower()}.', ''])
    for (uid, cat, pts, hid, cond, tit, ten, dit, den, rew) in U:
        rar = 'comune' if pts <= 10 else 'non comune' if pts <= 20 else 'raro' if pts <= 30 else 'epico' if pts <= 50 else 'leggendario'
        out.append([f'Ach.{uid}', cat, '', '', pts, rar, hid, cond, '', tit, ten, dit, den, rew])
    return out

if __name__ == '__main__':
    r = rows()
    w = csv.writer(open(sys.argv[1] if len(sys.argv) > 1 else 'achievements.csv', 'w', newline=''))
    w.writerow(['id','categoria','serie','livello','punti','rarita','nascosto','condizione','prerequisito','titolo_it','titolo_en','desc_it','desc_en','ricompensa'])
    w.writerows(r)
    print(len(r), 'achievements')
