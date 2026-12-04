"""Catalogo delle statistiche Zarevlia FPV (fonte unica; genera statistiche.csv).

Campi: id, categoria, tipo, unita, ambiti, dimensioni, nome_it, nome_en, desc_it, desc_en
- tipo:    COUNT (conteggio eventi) · SUM (somma di una quantità) · TIME (durata accumulata)
           MAX / MIN (record) · STREAK (serie consecutiva, salva anche il record) · SET (valori distinti)
           RATIO (derivata da altre due, non salvata)
- ambiti:  S = sortita (dal decollo alla fine del volo) · M = missione · G = sessione di gioco · C = carriera
- dimensioni: chiavi per cui la statistica è anche ripartita
           drone (famiglia/variante) · classe (classe bersaglio) · mappa · modalita (ACRO/ANGOLO/QUOTA/LOITER)
           meteo · stagione · luce (giorno/notte) · comando (gamepad/radiocomando/tastiera) · collegamento (RF/fibra)
           arma (carico) · zona (zona di impatto) · causa · tipo_missione · difficolta
"""

STATS = [
# ---------------------------------------------------------------- VOLO
('Stat.Flight.Time','Volo','TIME','s','SMGC','drone,modalita,mappa,meteo,stagione,luce,comando,collegamento','Tempo di volo','Flight time','Tempo trascorso in volo con motori armati.','Time spent airborne with motors armed.'),
('Stat.Flight.Distance','Volo','SUM','m','SMGC','drone,modalita,mappa,meteo,stagione,luce,collegamento','Distanza percorsa','Distance flown','Distanza percorsa in volo.','Distance travelled in flight.'),
('Stat.Flight.Arms','Volo','COUNT','','SMGC','drone,comando','Armamenti motori','Motor arms','Numero di volte in cui i motori sono stati armati.','Number of times the motors were armed.'),
('Stat.Flight.Takeoffs','Volo','COUNT','','MGC','drone,mappa','Decolli','Takeoffs','Decolli riusciti.','Successful takeoffs.'),
('Stat.Flight.Landings','Volo','COUNT','','MGC','drone,mappa','Atterraggi','Landings','Atterraggi integri a fine volo.','Intact landings at the end of a flight.'),
('Stat.Flight.PrecisionLandings','Volo','COUNT','','MGC','drone','Atterraggi di precisione','Precision landings','Atterraggi entro 1 m dal punto designato.','Landings within 1 m of the designated point.'),
('Stat.Flight.MaxSpeed','Volo','MAX','km/h','SMC','drone','Velocità massima','Top speed','Velocità al suolo più alta raggiunta.','Highest ground speed reached.'),
('Stat.Flight.MaxAltitude','Volo','MAX','m','SMC','drone','Quota massima','Max altitude','Quota più alta sopra il punto di decollo.','Highest altitude above the takeoff point.'),
('Stat.Flight.MaxRange','Volo','MAX','m','SMC','drone,collegamento','Distanza massima dal pilota','Max range from pilot','Distanza più grande fra drone e stazione di controllo.','Greatest distance between drone and ground station.'),
('Stat.Flight.MaxG','Volo','MAX','g','SMC','drone','Accelerazione massima','Max G-load','Accelerazione più alta sopportata dal telaio.','Highest acceleration sustained by the frame.'),
('Stat.Flight.LowLevelTime','Volo','TIME','s','SMC','drone,mappa','Volo radente','Low-level flight','Tempo in volo sotto i 3 m dal suolo a oltre 30 km/h.','Time flying below 3 m AGL above 30 km/h.'),
('Stat.Flight.HoverTime','Volo','TIME','s','SMC','drone','Tempo in stazionario','Hover time','Tempo in volo stazionario stabile.','Time spent in a stable hover.'),
('Stat.Flight.Flips','Volo','COUNT','','SMGC','drone','Flip e roll','Flips and rolls','Rotazioni complete di 360° su beccheggio o rollio.','Full 360° pitch or roll rotations.'),
('Stat.Flight.Gaps','Volo','COUNT','','SMC','drone,mappa','Passaggi stretti','Gap passes','Passaggi attraverso aperture strette (finestre, sotto ponti, fra rami).','Passes through tight openings (windows, under bridges, between branches).'),
('Stat.Flight.AcroTime','Volo','TIME','s','SMC','drone','Tempo in modalità acrobatica','Acro mode time','Tempo di volo in modalità ACRO.','Flight time in ACRO mode.'),
('Stat.Flight.NightTime','Volo','TIME','s','SMC','drone,mappa','Volo notturno','Night flight','Tempo di volo di notte.','Flight time at night.'),
('Stat.Flight.FogTime','Volo','TIME','s','SMC','drone,mappa','Volo nella nebbia','Fog flight','Tempo di volo con visibilità sotto 500 m.','Flight time with visibility under 500 m.'),
('Stat.Flight.WindTime','Volo','TIME','s','SMC','drone,mappa','Volo con vento forte','High-wind flight','Tempo di volo con vento medio sopra 10 m/s.','Flight time with mean wind above 10 m/s.'),
('Stat.Flight.FrostTime','Volo','TIME','s','SMC','drone,mappa','Volo nel gelo','Frost flight','Tempo di volo sotto i -10 °C.','Flight time below -10 °C.'),
('Stat.Flight.Sorties','Volo','COUNT','','MGC','drone,mappa,tipo_missione','Sortite','Sorties','Voli completati, con qualunque esito.','Flights completed, regardless of outcome.'),
('Stat.Flight.MapsFlown','Volo','SET','','C','','Località sorvolate','Locations flown','Località diverse in cui hai volato.','Distinct locations where you have flown.'),
('Stat.Flight.DronesFlown','Volo','SET','','C','','Varianti pilotate','Variants flown','Varianti di drone diverse pilotate.','Distinct drone variants flown.'),
# ---------------------------------------------------------------- ENERGIA
('Stat.Power.ConsumedMah','Energia','SUM','mAh','SMGC','drone','Carica consumata','Charge used','Carica di batteria consumata.','Battery charge used.'),
('Stat.Power.ConsumedWh','Energia','SUM','Wh','SMGC','drone','Energia consumata','Energy used','Energia elettrica consumata.','Electrical energy used.'),
('Stat.Power.MaxCurrent','Energia','MAX','A','SMC','drone','Corrente massima','Peak current','Corrente più alta assorbita dalla batteria.','Highest current drawn from the battery.'),
('Stat.Power.MinCellVoltage','Energia','MIN','V','SMC','drone','Tensione minima per cella','Lowest cell voltage','Tensione per cella più bassa raggiunta sotto carico.','Lowest per-cell voltage reached under load.'),
('Stat.Power.BatterySwaps','Energia','COUNT','','MGC','drone','Cambi batteria','Battery swaps','Batterie sostituite o ricaricate fra i voli.','Batteries swapped or recharged between flights.'),
('Stat.Power.LowBatteryReturns','Energia','COUNT','','MGC','drone','Rientri in riserva','Reserve returns','Rientri alla base con meno del 20% di carica.','Returns to base with less than 20% charge.'),
('Stat.Power.DepletedCrashes','Energia','COUNT','','MGC','drone','Schianti per batteria scarica','Depleted-battery crashes','Voli terminati per batteria esaurita.','Flights ended by a depleted battery.'),
('Stat.Power.MotorOverheats','Energia','COUNT','','MGC','drone','Surriscaldamenti motore','Motor overheats','Volte in cui un motore ha superato la temperatura limite.','Times a motor exceeded its temperature limit.'),
('Stat.Power.ColdStarts','Energia','COUNT','','MGC','drone','Decolli nel gelo','Cold starts','Decolli con batteria sotto 0 °C.','Takeoffs with the battery below 0 °C.'),
('Stat.Power.EfficiencyBest','Energia','MAX','m/mAh','SMC','drone','Efficienza migliore','Best efficiency','Distanza percorsa per mAh nella sortita più efficiente.','Distance per mAh in the most efficient sortie.'),
# ---------------------------------------------------------------- COLLEGAMENTO E GUERRA ELETTRONICA
('Stat.Link.JammedTime','Collegamento','TIME','s','SMC','drone,mappa,collegamento','Tempo sotto disturbo','Time under jamming','Tempo in volo dentro un campo di disturbo attivo.','Time airborne inside an active jamming field.'),
('Stat.Link.SignalLosses','Collegamento','COUNT','','SMGC','drone,causa','Perdite di segnale','Signal losses','Perdite complete del collegamento di comando o video.','Complete losses of control or video link.'),
('Stat.Link.SignalRecoveries','Collegamento','COUNT','','SMGC','drone','Collegamenti ripristinati','Links recovered','Collegamenti persi e poi recuperati in volo.','Links lost and then recovered in flight.'),
('Stat.Link.DegradedVideoTime','Collegamento','TIME','s','SMC','drone','Video degradato','Degraded video','Tempo con video disturbato o a bassa qualità.','Time with noisy or low-quality video.'),
('Stat.Link.ChannelHops','Collegamento','COUNT','','SMGC','drone','Cambi di canale','Channel changes','Cambi di frequenza o canale per evitare il disturbo.','Frequency or channel changes to evade jamming.'),
('Stat.Link.FiberLength','Collegamento','SUM','m','SMGC','drone','Fibra srotolata','Fiber paid out','Lunghezza di fibra ottica srotolata in volo.','Length of optical fiber paid out in flight.'),
('Stat.Link.FiberBreaks','Collegamento','COUNT','','MGC','drone,causa','Rotture della fibra','Fiber breaks','Cavi in fibra ottica tranciati o impigliati.','Optical fibers cut or snagged.'),
('Stat.Link.RelayTime','Collegamento','TIME','s','SMC','drone','Volo tramite ripetitore','Relayed flight','Tempo di volo con collegamento tramite ripetitore aereo.','Flight time linked through an airborne relay.'),
('Stat.Link.EWNeutralized','Collegamento','COUNT','','MGC','classe','Disturbatori neutralizzati','Jammers neutralized','Sistemi di disturbo nemici distrutti.','Enemy jamming systems destroyed.'),
# ---------------------------------------------------------------- COMBATTIMENTO
('Stat.Combat.Releases','Combattimento','COUNT','','SMGC','drone,arma','Sganci e attacchi','Releases and strikes','Carichi sganciati o attacchi in picchiata.','Payloads released or diving strikes.'),
('Stat.Combat.Hits','Combattimento','COUNT','','SMGC','drone,arma,classe,zona','Colpi a segno','Hits','Sganci o impatti che hanno colpito un bersaglio valido.','Releases or impacts that hit a valid target.'),
('Stat.Combat.Accuracy','Combattimento','RATIO','%','SMC','drone,arma','Precisione','Accuracy','Colpi a segno diviso sganci e attacchi.','Hits divided by releases and strikes.'),
('Stat.Combat.Destroyed','Combattimento','COUNT','','SMGC','drone,arma,classe,mappa','Bersagli distrutti','Targets destroyed','Mezzi, sistemi o posizioni distrutti.','Vehicles, systems or positions destroyed.'),
('Stat.Combat.Disabled','Combattimento','COUNT','','SMGC','drone,classe','Bersagli immobilizzati','Targets disabled','Mezzi resi inefficienti senza distruggerli.','Vehicles put out of action without destroying them.'),
('Stat.Combat.CriticalHits','Combattimento','COUNT','','SMGC','drone,classe','Colpi critici','Critical hits','Colpi in una zona critica (vano motore, tetto torretta, munizioni).','Hits in a critical zone (engine deck, turret roof, ammunition).'),
('Stat.Combat.MultiKillBest','Combattimento','MAX','','SMC','drone','Bersagli con un solo colpo','Targets with one strike','Massimo numero di bersagli neutralizzati con un singolo impatto o sgancio.','Most targets neutralized with a single impact or release.'),
('Stat.Combat.MovingHits','Combattimento','COUNT','','SMGC','drone,classe','Colpi su bersagli in movimento','Moving-target hits','Colpi su bersagli che si muovevano a oltre 15 km/h.','Hits on targets moving faster than 15 km/h.'),
('Stat.Combat.LongestStrike','Combattimento','MAX','m','SMC','drone,collegamento','Attacco più lontano','Longest strike','Distanza massima dal pilota di un colpo a segno.','Greatest pilot-to-target distance of a hit.'),
('Stat.Combat.HighValue','Combattimento','COUNT','','SMGC','classe','Bersagli ad alto valore','High-value targets','Difese aeree, lanciarazzi, radar, guerra elettronica, posti comando.','Air defences, rocket launchers, radars, EW, command posts.'),
('Stat.Combat.DroneTeams','Combattimento','COUNT','','SMGC','','Squadre droni nemiche','Enemy drone teams','Postazioni di pilotaggio nemiche neutralizzate.','Enemy drone-operator positions neutralized.'),
('Stat.Combat.Intercepts','Combattimento','COUNT','','SMGC','classe','Intercettazioni','Intercepts','Droni nemici abbattuti in volo.','Enemy drones shot down in flight.'),
('Stat.Combat.CagePenetrations','Combattimento','COUNT','','SMGC','classe','Griglie superate','Cage defeats','Colpi andati a segno nonostante griglie o reti anti-drone.','Hits scored despite anti-drone cages or nets.'),
('Stat.Combat.ScoreBest','Combattimento','MAX','pt','MC','tipo_missione','Punteggio migliore','Best score','Punteggio più alto ottenuto in una missione.','Highest score achieved in a mission.'),
('Stat.Combat.ValueDestroyed','Combattimento','SUM','cr','SMGC','classe','Valore distrutto','Value destroyed','Valore stimato dei mezzi nemici distrutti (crediti di gioco).','Estimated value of enemy assets destroyed (game credits).'),
# ---------------------------------------------------------------- RICOGNIZIONE E SUPPORTO
('Stat.Recon.TargetsSpotted','Ricognizione','COUNT','','SMGC','classe','Bersagli individuati','Targets spotted','Bersagli scoperti e segnalati per la prima volta.','Targets discovered and reported for the first time.'),
('Stat.Recon.ArtilleryAdjusted','Ricognizione','COUNT','','SMGC','','Tiri di artiglieria corretti','Artillery adjusted','Correzioni di tiro che hanno portato a un colpo a segno.','Fire corrections that led to a hit.'),
('Stat.Recon.AreaSurveyed','Ricognizione','SUM','km²','SMGC','mappa','Area ricognita','Area surveyed','Area coperta dalla telecamera in ricognizione.','Area covered by the camera on reconnaissance.'),
('Stat.Recon.ThermalSpots','Ricognizione','COUNT','','SMGC','classe','Rilevamenti termici','Thermal detections','Bersagli individuati con la termocamera.','Targets detected with the thermal camera.'),
('Stat.Recon.MinesSpotted','Ricognizione','COUNT','','SMGC','','Ordigni individuati','Mines spotted','Mine e ordigni segnalati al genio.','Mines and explosives reported to engineers.'),
('Stat.Recon.EscortTime','Ricognizione','TIME','s','SMGC','','Scorta dall\'alto','Overwatch time','Tempo di sorveglianza sopra unità amiche in movimento.','Time watching over friendly units on the move.'),
# ---------------------------------------------------------------- REGOLE D'INGAGGIO
('Stat.ROE.PositiveIDs','Regole d\'ingaggio','COUNT','','SMGC','classe','Identificazioni positive','Positive IDs','Bersagli identificati correttamente prima dell\'attacco.','Targets correctly identified before attacking.'),
('Stat.ROE.Violations','Regole d\'ingaggio','COUNT','','SMGC','causa','Violazioni delle regole d\'ingaggio','ROE violations','Attacchi contro civili, osservatori, soccorsi o chi si arrende.','Attacks on civilians, observers, aid or surrendering personnel.'),
('Stat.ROE.FriendlyFire','Regole d\'ingaggio','COUNT','','SMGC','classe','Fuoco amico','Friendly fire','Colpi su unità amiche.','Hits on friendly units.'),
('Stat.ROE.HoldFire','Regole d\'ingaggio','COUNT','','SMGC','','Attacchi annullati','Strikes aborted','Attacchi interrotti per presenza di civili o identificazione incerta.','Strikes called off because of civilians or uncertain identification.'),
('Stat.ROE.CleanMissionStreak','Regole d\'ingaggio','STREAK','','C','','Missioni senza violazioni','Clean missions in a row','Missioni consecutive senza violazioni né fuoco amico.','Consecutive missions with no violations or friendly fire.'),
('Stat.ROE.Surrenders','Regole d\'ingaggio','COUNT','','SMGC','','Rese accettate','Surrenders accepted','Nemici che si arrendono guidati verso le linee amiche.','Surrendering enemies guided to friendly lines.'),
# ---------------------------------------------------------------- PERDITE
('Stat.Loss.Drones','Perdite','COUNT','','SMGC','drone,causa,mappa','Droni persi','Drones lost','Droni persi per qualunque causa (esclusi gli FPV monouso a segno).','Drones lost to any cause (excluding one-way FPVs that hit).'),
('Stat.Loss.Crashes','Perdite','COUNT','','SMGC','drone,causa','Schianti','Crashes','Impatti oltre la soglia di distruzione.','Impacts above the destruction threshold.'),
('Stat.Loss.PropStrikes','Perdite','COUNT','','SMGC','drone','Eliche rotte','Broken props','Eliche danneggiate in collisione.','Propellers damaged in collisions.'),
('Stat.Loss.ShotDown','Perdite','COUNT','','SMGC','drone,causa','Abbattuto','Shot down','Droni abbattuti dal fuoco nemico o da intercettori.','Drones downed by enemy fire or interceptors.'),
('Stat.Loss.PowerLines','Perdite','COUNT','','SMGC','drone','Linee elettriche','Power lines','Droni persi contro cavi e linee elettriche.','Drones lost to cables and power lines.'),
('Stat.Loss.SelfDamage','Perdite','COUNT','','SMGC','drone','Danni da proprio carico','Own-payload damage','Droni danneggiati dalla propria munizione.','Drones damaged by their own munition.'),
('Stat.Loss.SurvivalStreak','Perdite','STREAK','','C','drone','Sortite senza perdite','Sorties without loss','Sortite consecutive di droni riutilizzabili rientrati integri.','Consecutive reusable-drone sorties that came back intact.'),
# ---------------------------------------------------------------- MISSIONI E CARRIERA
('Stat.Mission.Started','Missioni','COUNT','','GC','tipo_missione,mappa,difficolta','Missioni iniziate','Missions started','Missioni avviate.','Missions started.'),
('Stat.Mission.Completed','Missioni','COUNT','','GC','tipo_missione,mappa,difficolta','Missioni completate','Missions completed','Missioni concluse con successo.','Missions completed successfully.'),
('Stat.Mission.Failed','Missioni','COUNT','','GC','tipo_missione,causa','Missioni fallite','Missions failed','Missioni concluse senza raggiungere l\'obiettivo.','Missions ended without reaching the objective.'),
('Stat.Mission.SecondaryObjectives','Missioni','COUNT','','MGC','tipo_missione','Obiettivi secondari','Secondary objectives','Obiettivi secondari completati.','Secondary objectives completed.'),
('Stat.Mission.PerfectRuns','Missioni','COUNT','','GC','tipo_missione,difficolta','Missioni perfette','Perfect missions','Missioni con tutti gli obiettivi, nessuna violazione e nessun drone riutilizzabile perso.','Missions with every objective, no violations and no reusable drone lost.'),
('Stat.Mission.SuccessStreak','Missioni','STREAK','','C','','Successi consecutivi','Success streak','Missioni consecutive completate.','Consecutive missions completed.'),
('Stat.Mission.FastestTime','Missioni','MIN','s','C','tipo_missione','Tempo record','Record time','Completamento più rapido per ciascuna missione.','Fastest completion of each mission.'),
('Stat.Mission.CampaignChapters','Missioni','SET','','C','','Capitoli della campagna','Campaign chapters','Capitoli della campagna completati.','Campaign chapters completed.'),
('Stat.Mission.DefenseWaves','Missioni','COUNT','','MGC','mappa','Ondate respinte','Waves repelled','Ondate nemiche respinte nelle missioni di difesa.','Enemy waves repelled in defence missions.'),
('Stat.Career.Days','Carriera','SET','','C','','Giorni di servizio','Days of service','Giorni di calendario diversi in cui hai giocato.','Distinct calendar days on which you played.'),
('Stat.Career.PlayTime','Carriera','TIME','s','GC','','Tempo di gioco','Play time','Tempo totale di gioco.','Total play time.'),
('Stat.Career.Points','Carriera','SUM','pt','C','','Punti Melchior','Melchior points','Somma dei punti degli achievements sbloccati.','Sum of points from unlocked achievements.'),
# ---------------------------------------------------------------- ADDESTRAMENTO E GARE
('Stat.Training.Courses','Addestramento','SET','','C','','Corsi completati','Courses completed','Corsi del poligono completati.','Training-range courses completed.'),
('Stat.Training.RangeTime','Addestramento','TIME','s','GC','','Tempo al poligono','Range time','Tempo di volo nelle aree d\'addestramento.','Flight time in training areas.'),
('Stat.Training.Gates','Addestramento','COUNT','','SMGC','','Porte superate','Gates cleared','Porte di percorso superate.','Course gates cleared.'),
('Stat.Training.Laps','Addestramento','COUNT','','SMGC','mappa','Giri completati','Laps completed','Giri di gara completati.','Race laps completed.'),
('Stat.Training.BestLap','Addestramento','MIN','s','C','mappa','Giro più veloce','Fastest lap','Miglior tempo sul giro per ciascun percorso.','Best lap time on each course.'),
('Stat.Training.RaceWins','Addestramento','COUNT','','GC','mappa','Gare vinte','Races won','Gare concluse al primo posto.','Races finished in first place.'),
# ---------------------------------------------------------------- OFFICINA E HARDWARE
('Stat.Workshop.PresetsBuilt','Officina','COUNT','','C','','Configurazioni create','Builds created','Configurazioni di drone create e salvate.','Drone builds created and saved.'),
('Stat.Workshop.ComponentsUsed','Officina','SET','','C','','Componenti provati','Components tried','Componenti diversi montati almeno una volta.','Distinct components fitted at least once.'),
('Stat.Workshop.CustomFlightTime','Officina','TIME','s','C','','Volo con configurazioni proprie','Custom-build flight','Tempo di volo con configurazioni create da te.','Flight time on builds you created.'),
('Stat.Workshop.MaxTakeoffWeight','Officina','MAX','g','C','drone','Peso massimo al decollo','Max takeoff weight','Peso più alto con cui hai decollato.','Heaviest takeoff weight you flew.'),
('Stat.Workshop.PIDTunes','Officina','COUNT','','C','drone','Regolazioni PID','PID tunes','Profili PID modificati e provati in volo.','PID profiles edited and flight-tested.'),
('Stat.Hardware.RCTime','Hardware','TIME','s','C','','Volo con radiocomando','Transmitter flight','Tempo di volo con un radiocomando reale.','Flight time with a real RC transmitter.'),
('Stat.Hardware.GamepadTime','Hardware','TIME','s','C','','Volo con gamepad','Gamepad flight','Tempo di volo con il gamepad.','Flight time with the gamepad.'),
('Stat.Hardware.Calibrations','Hardware','COUNT','','C','','Calibrazioni','Calibrations','Calibrazioni complete di un dispositivo di comando.','Complete calibrations of a control device.'),
# ---------------------------------------------------------------- Attacco con la carica d'urto, strutture, convogli (2026-12-04)
('Stat.Strike.Attacks','Combattimento','COUNT','','SMGC','drone','Attacchi con la carica d\'urto','Impact-charge strikes','Attacchi in cui la carica d\'urto si è innescata.','Strikes in which the impact charge triggered.'),
('Stat.Strike.Hits','Combattimento','COUNT','','SMGC','drone','Attacchi a segno','Strikes on target','Attacchi con la carica d\'urto che hanno colpito un bersaglio valido.','Impact-charge strikes that hit a valid target.'),
('Stat.Strike.Accuracy','Combattimento','RATIO','%','SMC','drone','Precisione degli attacchi','Strike accuracy','Attacchi a segno diviso attacchi.','Strikes on target divided by strikes.'),
('Stat.Strike.MaxSpeed','Combattimento','MAX','km/h','SMC','drone','Arrivo più veloce','Fastest arrival','Velocità d\'arrivo più alta di un attacco a segno.','Highest arrival speed of a strike on target.'),
('Stat.Strike.Duds','Combattimento','COUNT','','SMGC','causa','Cariche non innescate','Charges not triggered','Urti con la carica d\'urto a bordo in cui l\'innesco non è scattato.','Impacts with the charge aboard in which the trigger did not fire.'),
('Stat.Structure.BaysDown','Combattimento','COUNT','','SMGC','ruolo','Campate abbattute','Bays brought down','Tratti di muro o di tetto di strutture autorizzate fatti cadere.','Wall or roof bays of authorized structures brought down.'),
('Stat.Structure.Collapsed','Combattimento','COUNT','','SMGC','','Strutture crollate','Structures collapsed','Strutture autorizzate fatte crollare.','Authorized structures brought to collapse.'),
('Stat.Convoy.Halted','Combattimento','COUNT','','SMGC','','Convogli fermati','Convoys halted','Volte in cui una colonna nemica si è fermata per un mezzo messo fuori gioco.','Times an enemy column stopped because a vehicle was put out of action.'),
('Stat.Convoy.Lost','Combattimento','COUNT','','SMGC','','Convogli annientati','Convoys wiped out','Colonne nemiche che hanno perso tutti i mezzi.','Enemy columns that lost every vehicle.'),
('Stat.Loss.Expended','Perdite','COUNT','','SMGC','drone','Droni impiegati in attacco','Drones expended in strikes','Droni finiti sul bersaglio con la carica d\'urto: non sono perdite.','Drones that ended on the target with the impact charge: not losses.'),
('Stat.Combat.Fires','Combattimento','COUNT','','SMGC','classe','Incendi appiccati','Fires started','Mezzi nemici che hanno preso fuoco per un colpo.','Enemy vehicles set on fire by a hit.'),
]

DIM_DESC = {
 'drone':'famiglia e variante di drone','classe':'classe del bersaglio (25 classi)','mappa':'località','modalita':'modalità di volo',
 'meteo':'condizione meteo','stagione':'stagione','luce':'giorno o notte','comando':'dispositivo di comando','collegamento':'RF o fibra ottica',
 'arma':'tipo di carico','zona':'zona di impatto','causa':'causa','tipo_missione':'tipo di missione','difficolta':'difficoltà'}

if __name__ == '__main__':
    import csv, sys
    w = csv.writer(open(sys.argv[1] if len(sys.argv) > 1 else 'statistiche.csv', 'w', newline=''))
    w.writerow(['id','categoria','tipo','unita','ambiti','dimensioni','nome_it','nome_en','desc_it','desc_en'])
    w.writerows(STATS)
    print(len(STATS), 'statistiche')
