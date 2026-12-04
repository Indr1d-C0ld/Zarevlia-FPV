# Melchior Stats — statistiche e achievements della piattaforma interna

Motore C++20 senza dipendenze (né Steam né Unreal) che applica il catalogo approvato in
[`design/02_statistiche_e_achievements.md`](../design/02_statistiche_e_achievements.md):
112 statistiche, 115 regole evento → statistica (due sono rapporti di precisione), 475 achievements, 30 gradi.

```bash
cmake -S stats -B stats/build -G Ninja && cmake --build stats/build && stats/build/melstats_tests
```

## Come si usa

```cpp
mel::Catalog cat = mel::Catalog::load("design/achievements");   // CSV generati dagli script Python
mel::StatsEngine st(cat);
st.load("profilo.mel");                                         // con copie di sicurezza
st.beginSession();
st.beginMission({{"drone", "Vespra-F"}, {"mappa", "Ostylka"}, {"stagione", "inverno"}, {"difficolta", "veterano"}});
st.beginSortie({{"modalita", "ACRO"}, {"collegamento", "fibra"}});
st.publish(mel::GameEvent("Flight.Tick", dt).with("velocita", 96).with("fibra", 0.4));
st.publish(mel::GameEvent("Combat.Destroyed").with("classe", "CC").with("bersaglio", "T-7"));
st.endSortie(false);
st.publish(mel::GameEvent("Mission.Completed").with("violazioni", 0));
st.endMission();
for (const auto& u : st.drainNotifications()) { /* notifica: titolo, punti, rarità */ }
st.save("profilo.mel");
```

## Componenti

| File | Contenuto |
|---|---|
| `catalog.*`, `csv.cpp` | lettura dei CSV; traduzione delle condizioni in strutture dati; dimensioni e domini ricavati dalle condizioni; indice dei prerequisiti |
| `engine.*` | ambiti (sortita, missione, sessione, carriera, campagna) con ripartizione per combinazione di dimensioni; regole evento → statistica; indice inverso statistica → achievements; condizioni differite; eventi correlati; aiuti; record con contesto; punti, gradi, ricompense; soglie simboliche |
| `profile.cpp` | profilo testuale versionato con somma di controllo FNV-1a, scrittura atomica e 3 copie a rotazione; esportazione CSV e JSON |

## Regole

- **Condizioni differite**: una clausola con termini di sortita o missione che possono peggiorare (`==`, `<=`, rapporti, minimi) si valuta a fine sortita o missione; quelle che possono solo crescere si sbloccano subito.
- **Eventi correlati**: `evento(A) & evento(B)[stesso_bersaglio,entro=300s]` e `[stessa_sortita]` usano una memoria degli eventi recenti.
- **Aiuti**: con aiuti attivi le statistiche di carriera vanno nell'archivio "assistito" e nessun achievement si sblocca fino a fine missione.
- **Regole d'ingaggio**: gli eventi di combattimento con `violazione=sì` non contano; un FPV monouso che colpisce il bersaglio non è un drone perso.
- **Prerequisiti**: i livelli di una serie si sbloccano in ordine anche quando un salto supera più soglie insieme.
- **Soglie simboliche**: `>=tutti` e `>=tutti_i_corsi_base` si risolvono con `setConstant` quando il contenuto del gioco è noto.

## Stato

16 test sul catalogo reale (si carica senza errori, tutte le 455 condizioni si traducono, ogni statistica ha almeno una regola). Costo misurato: ~20 µs per evento di volo con contesto completo. Prossimo passo: integrazione nel gioco come `UMelStatsSubsystem` / `UMelAchievementsSubsystem` (fase R6 e interfaccia).
