"""Regole evento → statistica (genera regole_eventi.csv). Dipende da statistiche.py.

I sistemi di gioco pubblicano eventi (etichetta + valore + attributi di contesto); nessuno scrive le statistiche
direttamente. Ogni regola dice quale statistica aggiorna un evento, come, e a quali condizioni.

Campi: evento, statistica, operazione, valore, filtro
- operazione: somma · conta · massimo · minimo · insieme (valore distinto) · serie+ (allunga la serie) ·
              serie0 (interrompe la serie) · rapporto (statistica derivata: valore = "Stat.A/Stat.B", in %)
- valore:     vuoto = valore dell'evento · nome di un attributo dell'evento o del contesto
- filtro:     condizioni sugli attributi separate da virgole (=, !=, >=, <=, >, <)

Regole generali:
- gli eventi di combattimento in violazione delle regole d'ingaggio (violazione=sì) non contano per il combattimento;
- un FPV monouso che colpisce il bersaglio non è un drone perso (causa=impatto_bersaglio).
Convenzione: un evento la cui etichetta è l'id di una statistica ("Stat.…") la aggiorna direttamente.

Eventi principali (attributi più usati):
  Flight.Tick (valore = dt in s): velocita [km/h], quota [m], distanza_pilota [m], g, distanza [m nel passo],
      radente, stazionario, sotto_disturbo, video_degradato, ripetitore, scorta, configurazione_propria (sì/no),
      vento [m/s], temperatura_aria [°C], mah, wh [nel passo], corrente [A], tensione_cella [V], fibra [m nel passo]
  Session.Tick (valore = dt in s): modalita_gioco
  Flight.Armed, Flight.Takeoff (peso_decollo [g], temperatura_aria), Flight.Landed (precisione, carica [%], efficienza)
  Flight.Flip, Flight.GapPass, Sortie.Ended (perso), Power.BatterySwap, Power.MotorOverheat
  Link.Lost (causa), Link.Recovered, Link.ChannelHop, Link.FiberBreak (causa), EW.Neutralized (classe)
  Combat.Release (arma), Combat.Hit (classe, zona, critico, bersaglio_in_movimento, griglia_superata, violazione),
  Combat.Destroyed (classe, valore_bersaglio, alto_valore, ruolo, distanza_pilota), Combat.Disabled,
  Combat.MultiKill (bersagli), Combat.Intercept
  Recon.Spotted (classe, camera, oggetto), Recon.ArtilleryAdjusted, Recon.AreaSurveyed (valore = km²)
  ROE.PositiveID, ROE.Violation (causa), ROE.FriendlyFire, ROE.HoldFire, ROE.Surrender
  Loss.Drone (causa), Loss.Crash (causa), Loss.PropStrike, Loss.ShotDown, Loss.PowerLine, Loss.SelfDamage
  Mission.Started, Mission.Completed (violazioni, perfetta, obiettivi_secondari, tempo, punteggio), Mission.Failed,
  Mission.WaveRepelled, Campaign.ChapterCompleted (capitolo), Campaign.Completed, Session.Started (data)
  Training.CourseCompleted (corso), Training.Gate, Training.Lap (tempo), Training.RaceWon
  Workshop.Saved, Workshop.ComponentUsed (componente), Workshop.PIDTest, Hardware.Calibration
"""
import csv, sys
from statistiche import STATS

NO_VIOL = 'violazione!=sì'

RULES = [
# ---------------------------------------------------------------- Volo (passo di simulazione)
('Flight.Tick', 'Stat.Flight.Time', 'somma', '', ''),
('Flight.Tick', 'Stat.Flight.Distance', 'somma', 'distanza', ''),
('Flight.Tick', 'Stat.Flight.MaxSpeed', 'massimo', 'velocita', ''),
('Flight.Tick', 'Stat.Flight.MaxAltitude', 'massimo', 'quota', ''),
('Flight.Tick', 'Stat.Flight.MaxRange', 'massimo', 'distanza_pilota', ''),
('Flight.Tick', 'Stat.Flight.MaxG', 'massimo', 'g', ''),
('Flight.Tick', 'Stat.Flight.LowLevelTime', 'somma', '', 'radente=sì'),
('Flight.Tick', 'Stat.Flight.HoverTime', 'somma', '', 'stazionario=sì'),
('Flight.Tick', 'Stat.Flight.AcroTime', 'somma', '', 'modalita=ACRO'),
('Flight.Tick', 'Stat.Flight.NightTime', 'somma', '', 'luce=notte'),
('Flight.Tick', 'Stat.Flight.FogTime', 'somma', '', 'meteo=nebbia'),
('Flight.Tick', 'Stat.Flight.WindTime', 'somma', '', 'vento>=10'),
('Flight.Tick', 'Stat.Flight.FrostTime', 'somma', '', 'temperatura_aria<=-5'),
('Flight.Tick', 'Stat.Power.ConsumedMah', 'somma', 'mah', ''),
('Flight.Tick', 'Stat.Power.ConsumedWh', 'somma', 'wh', ''),
('Flight.Tick', 'Stat.Power.MaxCurrent', 'massimo', 'corrente', ''),
('Flight.Tick', 'Stat.Power.MinCellVoltage', 'minimo', 'tensione_cella', ''),
('Flight.Tick', 'Stat.Link.JammedTime', 'somma', '', 'sotto_disturbo=sì'),
('Flight.Tick', 'Stat.Link.DegradedVideoTime', 'somma', '', 'video_degradato=sì'),
('Flight.Tick', 'Stat.Link.FiberLength', 'somma', 'fibra', ''),
('Flight.Tick', 'Stat.Link.RelayTime', 'somma', '', 'ripetitore=sì'),
('Flight.Tick', 'Stat.Recon.EscortTime', 'somma', '', 'scorta=sì'),
('Flight.Tick', 'Stat.Workshop.CustomFlightTime', 'somma', '', 'configurazione_propria=sì'),
('Flight.Tick', 'Stat.Hardware.RCTime', 'somma', '', 'comando=radiocomando'),
('Flight.Tick', 'Stat.Hardware.GamepadTime', 'somma', '', 'comando=gamepad'),
# ---------------------------------------------------------------- Volo (eventi)
('Flight.Armed', 'Stat.Flight.Arms', 'conta', '', ''),
('Flight.Takeoff', 'Stat.Flight.Takeoffs', 'conta', '', ''),
('Flight.Takeoff', 'Stat.Flight.MapsFlown', 'insieme', 'mappa', ''),
('Flight.Takeoff', 'Stat.Flight.DronesFlown', 'insieme', 'drone', ''),
('Flight.Takeoff', 'Stat.Power.ColdStarts', 'conta', '', 'temperatura_aria<=-10'),
('Flight.Takeoff', 'Stat.Workshop.MaxTakeoffWeight', 'massimo', 'peso_decollo', ''),
('Flight.Landed', 'Stat.Flight.Landings', 'conta', '', ''),
('Flight.Landed', 'Stat.Flight.PrecisionLandings', 'conta', '', 'precisione=sì'),
('Flight.Landed', 'Stat.Power.LowBatteryReturns', 'conta', '', 'carica<=20'),
('Flight.Landed', 'Stat.Power.EfficiencyBest', 'massimo', 'efficienza', ''),
('Flight.Flip', 'Stat.Flight.Flips', 'conta', '', ''),
('Flight.GapPass', 'Stat.Flight.Gaps', 'conta', '', ''),
('Sortie.Ended', 'Stat.Flight.Sorties', 'conta', '', ''),
('Sortie.Ended', 'Stat.Loss.SurvivalStreak', 'serie+', '', 'perso=no,carico!=carica_urto'),   # un drone con la carica d'urto non è «riutilizzabile»: la sortita non allunga la serie
('Sortie.Ended', 'Stat.Loss.SurvivalStreak', 'serie0', '', 'perso=sì'),
# ---------------------------------------------------------------- Energia
('Power.BatterySwap', 'Stat.Power.BatterySwaps', 'conta', '', ''),
('Power.MotorOverheat', 'Stat.Power.MotorOverheats', 'conta', '', ''),
('Loss.Crash', 'Stat.Power.DepletedCrashes', 'conta', '', 'causa=batteria_scarica'),
# ---------------------------------------------------------------- Collegamento
('Link.Lost', 'Stat.Link.SignalLosses', 'conta', '', ''),
('Link.Recovered', 'Stat.Link.SignalRecoveries', 'conta', '', ''),
('Link.ChannelHop', 'Stat.Link.ChannelHops', 'conta', '', ''),
('Link.FiberBreak', 'Stat.Link.FiberBreaks', 'conta', '', ''),
('EW.Neutralized', 'Stat.Link.EWNeutralized', 'conta', '', ''),
# ---------------------------------------------------------------- Combattimento
('Combat.Release', 'Stat.Combat.Releases', 'conta', '', ''),
('Combat.Hit', 'Stat.Combat.Hits', 'conta', '', NO_VIOL),
('Combat.Hit', 'Stat.Combat.MovingHits', 'conta', '', NO_VIOL + ',bersaglio_in_movimento=sì'),
('Combat.Hit', 'Stat.Combat.CriticalHits', 'conta', '', NO_VIOL + ',critico=sì'),
('Combat.Hit', 'Stat.Combat.CagePenetrations', 'conta', '', NO_VIOL + ',griglia_superata=sì'),
('', 'Stat.Combat.Accuracy', 'rapporto', 'Stat.Combat.Hits/Stat.Combat.Releases', ''),
('Combat.Destroyed', 'Stat.Combat.Destroyed', 'conta', '', NO_VIOL),
('Combat.Destroyed', 'Stat.Combat.ValueDestroyed', 'somma', 'valore_bersaglio', NO_VIOL),
('Combat.Destroyed', 'Stat.Combat.HighValue', 'conta', '', NO_VIOL + ',alto_valore=sì'),
('Combat.Destroyed', 'Stat.Combat.DroneTeams', 'conta', '', NO_VIOL + ',ruolo=squadra_droni'),
('Combat.Destroyed', 'Stat.Combat.LongestStrike', 'massimo', 'distanza_pilota', NO_VIOL),
('Combat.Disabled', 'Stat.Combat.Disabled', 'conta', '', NO_VIOL),
('Combat.MultiKill', 'Stat.Combat.MultiKillBest', 'massimo', 'bersagli', NO_VIOL),
('Combat.Intercept', 'Stat.Combat.Intercepts', 'conta', '', NO_VIOL),
('Mission.Completed', 'Stat.Combat.ScoreBest', 'massimo', 'punteggio', ''),
# ---------------------------------------------------------------- Ricognizione
('Recon.Spotted', 'Stat.Recon.TargetsSpotted', 'conta', '', ''),
('Recon.Spotted', 'Stat.Recon.ThermalSpots', 'conta', '', 'camera=termica'),
('Recon.Spotted', 'Stat.Recon.MinesSpotted', 'conta', '', 'oggetto=ordigno'),
('Recon.ArtilleryAdjusted', 'Stat.Recon.ArtilleryAdjusted', 'conta', '', ''),
('Recon.AreaSurveyed', 'Stat.Recon.AreaSurveyed', 'somma', '', ''),
# ---------------------------------------------------------------- Regole d'ingaggio
('ROE.PositiveID', 'Stat.ROE.PositiveIDs', 'conta', '', ''),
('ROE.Violation', 'Stat.ROE.Violations', 'conta', '', ''),
('ROE.FriendlyFire', 'Stat.ROE.FriendlyFire', 'conta', '', ''),
('ROE.HoldFire', 'Stat.ROE.HoldFire', 'conta', '', ''),
('ROE.Surrender', 'Stat.ROE.Surrenders', 'conta', '', ''),
('Mission.Completed', 'Stat.ROE.CleanMissionStreak', 'serie+', '', 'violazioni=0'),
('Mission.Completed', 'Stat.ROE.CleanMissionStreak', 'serie0', '', 'violazioni>=1'),
# ---------------------------------------------------------------- Perdite
('Loss.Drone', 'Stat.Loss.Drones', 'conta', '', 'causa!=impatto_bersaglio'),
('Loss.Crash', 'Stat.Loss.Crashes', 'conta', '', ''),
('Loss.PropStrike', 'Stat.Loss.PropStrikes', 'conta', '', ''),
('Loss.ShotDown', 'Stat.Loss.ShotDown', 'conta', '', ''),
('Loss.PowerLine', 'Stat.Loss.PowerLines', 'conta', '', ''),
('Loss.SelfDamage', 'Stat.Loss.SelfDamage', 'conta', '', ''),
# ---------------------------------------------------------------- Missioni e carriera
('Mission.Started', 'Stat.Mission.Started', 'conta', '', ''),
('Mission.Completed', 'Stat.Mission.Completed', 'conta', '', ''),
('Mission.Completed', 'Stat.Mission.SecondaryObjectives', 'somma', 'obiettivi_secondari', ''),
('Mission.Completed', 'Stat.Mission.PerfectRuns', 'conta', '', 'perfetta=sì'),
('Mission.Completed', 'Stat.Mission.SuccessStreak', 'serie+', '', ''),
('Mission.Completed', 'Stat.Mission.FastestTime', 'minimo', 'tempo', ''),
('Mission.Failed', 'Stat.Mission.Failed', 'conta', '', ''),
('Mission.Failed', 'Stat.Mission.SuccessStreak', 'serie0', '', ''),
('Mission.WaveRepelled', 'Stat.Mission.DefenseWaves', 'conta', '', ''),
('Campaign.ChapterCompleted', 'Stat.Mission.CampaignChapters', 'insieme', 'capitolo', ''),
('Session.Started', 'Stat.Career.Days', 'insieme', 'data', ''),
('Session.Tick', 'Stat.Career.PlayTime', 'somma', '', ''),
('Mission.Completed', 'Stat.Career.Points', 'somma', 'punteggio', ''),
# ---------------------------------------------------------------- Addestramento
('Training.CourseCompleted', 'Stat.Training.Courses', 'insieme', 'corso', ''),
('Session.Tick', 'Stat.Training.RangeTime', 'somma', '', 'modalita_gioco=poligono'),
('Training.Gate', 'Stat.Training.Gates', 'conta', '', ''),
('Training.Lap', 'Stat.Training.Laps', 'conta', '', ''),
('Training.Lap', 'Stat.Training.BestLap', 'minimo', 'tempo', ''),
('Training.RaceWon', 'Stat.Training.RaceWins', 'conta', '', ''),
# ---------------------------------------------------------------- Officina e hardware
('Workshop.Saved', 'Stat.Workshop.PresetsBuilt', 'conta', '', ''),
('Workshop.ComponentUsed', 'Stat.Workshop.ComponentsUsed', 'insieme', 'componente', ''),
('Workshop.PIDTest', 'Stat.Workshop.PIDTunes', 'conta', '', ''),
('Hardware.Calibration', 'Stat.Hardware.Calibrations', 'conta', '', ''),
# ---------------------------------------------------------------- Attacco con la carica d'urto, strutture, convogli (2026-12-04)
('Strike.Detonated', 'Stat.Strike.Attacks', 'conta', '', ''),
('Strike.Detonated', 'Stat.Strike.Hits', 'conta', '', NO_VIOL + ',a_segno=sì'),
('Strike.Detonated', 'Stat.Strike.MaxSpeed', 'massimo', 'velocita', NO_VIOL + ',a_segno=sì'),
('', 'Stat.Strike.Accuracy', 'rapporto', 'Stat.Strike.Hits/Stat.Strike.Attacks', ''),
('Strike.Dud', 'Stat.Strike.Duds', 'conta', '', ''),
('Structure.PartDown', 'Stat.Structure.BaysDown', 'conta', '', NO_VIOL),
('Structure.Collapsed', 'Stat.Structure.Collapsed', 'conta', '', NO_VIOL),
('Convoy.Struck', 'Stat.Convoy.Halted', 'conta', '', NO_VIOL),
('Convoy.Destroyed', 'Stat.Convoy.Lost', 'conta', '', NO_VIOL),
('Combat.Fire', 'Stat.Combat.Fires', 'conta', '', NO_VIOL),
('Loss.Drone', 'Stat.Loss.Expended', 'conta', '', 'causa=impatto_bersaglio'),
]

OPS = {'somma', 'conta', 'massimo', 'minimo', 'insieme', 'serie+', 'serie0', 'rapporto'}

if __name__ == '__main__':
    ids = {s[0] for s in STATS}
    err = [f'statistica inesistente {r[1]}' for r in RULES if r[1] not in ids]
    err += [f'operazione sconosciuta {r[2]}' for r in RULES if r[2] not in OPS]
    covered = {r[1] for r in RULES}
    err += [f'statistica senza regole {s}' for s in sorted(ids - covered)]
    with open('regole_eventi.csv', 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['evento', 'statistica', 'operazione', 'valore', 'filtro'])
        w.writerows(RULES)
    print('regole', len(RULES), '| statistiche coperte', len(covered), 'su', len(ids), '| errori', len(err))
    for e in err: print(' -', e)
    sys.exit(1 if err else 0)
