#!/usr/bin/env bash
# Avvia Zarevlia FPV come gioco sulla mappa di Zarevlia (senza l'editor). Le opzioni in più passano al gioco, per esempio:
#   tools/ue/run_game.sh -MelMondoNuovo          mondo nuovo, senza caricare né salvare
#   tools/ue/run_game.sh -MelOra=21 -MelGiorni=3  prova a un'altra ora o in un altro giorno (non salva)
#   tools/ue/run_game.sh -MelFps                  fotogrammi al secondo e stato della radio nel registro
#   tools/ue/run_game.sh --opzioni                elenco di tutte le opzioni del gioco
set -euo pipefail
if [[ "${1:-}" == "--opzioni" || "${1:-}" == "-h" || "${1:-}" == "--help" ]]; then
  cat <<'FINE'
Opzioni di Zarevlia FPV (si aggiungono a tools/ue/run_game.sh; in gioco, H mostra i comandi)

MONDO
  -MelMondoNuovo            mondo nuovo, senza caricare né salvare
  -MelSeme=<n>              seme del mondo nuovo
  -MelGiorni=<n>            avanza di n giorni prima di partire (non salva)
  -MelOra=<0–24>            avanza fino a quell'ora locale (non salva)
  -MelScalaTempo=<n>        scala del tempo del mondo
  -MelNuvole=<0–1>  -MelPioggia=<mm/h>  -MelNeve=<mm/h>  -MelSenzaNuvole    meteo forzato
  -MelSenzaVicini           spegne mezzi, apparati e persone della zona vicina
  -MelMostraMezzi           tutti i modelli in fila, 105 m a est della partenza
  -MelFilaX=<m>             sposta quella fila (negativo: a ovest, davanti al drone)

DRONE E COLLEGAMENTO
  -MelDrone=F               Vespra-F in fibra ottica (senza: Vespra-7 radio)
  -MelVideo=digitale        video digitale con OSD in alta definizione (senza: analogico)
  -MelVtx=25|200|600        potenza del trasmettitore video alla partenza, in mW
  -MelCarico=<kg>           carico sotto il drone (per esempio 0.6; senza: nessuno)
  -MelRipetitore=1|2|3      1 aerostato Celvo-A, 2 ripetitore a terra Torvi-R, 3 drone madre Albatra-M

PARTENZA
  -MelPartenzaMappa         dal centro della mappa invece che dal campo droni di Gledninsk
  -MelStartX=<m> -MelStartY=<m>   partenza altrove (coordinate del simulatore)
  -MelStartAlt=<m>          parte in volo a quella quota, con i comandi automatici in QUOTA
  -MelPitch=<0–1>           con i comandi automatici: avanti a quel beccheggio
  -MelCamPitch=<gradi>      inclinazione della telecamera

SCHERMO
  -MelSenzaHud              senza OSD né riquadri
  -MelComandi               apre la schermata dei comandi all'avvio
  -MelGcs  -MelGcsScheda=<0–2>    stazione di terra aperta all'avvio, sulla scheda indicata
  -MelGcsProva              dopo 20 s di volo calcola la copertura a 50 m e prende un rilevamento

AUDIO
  -MelSenzaAudio            senza audio
  -MelAudio=realistico      il drone si sente solo vicino alla stazione (senza: come a bordo)
  -MelVolume=<0–2>          volume generale

PROVE AUTOMATICHE
  -MelFps                   fotogrammi al secondo e stato della radio nel registro, ogni 5 s
  -MelElencaFormazioni      scrive nel registro dove sono le formazioni
  -MelScreenshot=<s>        immagine dopo s secondi (Saved/Immagini/drone.png), poi uscita
  -MelAccetta               accetta da solo il primo compito offerto
  -MelIngaggio              il comando offre subito un ingaggio, accettato
  -MelMissione[=ingaggio]   il comando propone subito una missione (con un ingaggio, se chiesto), accettata
  -MelMissioneProva=<s>     dopo s secondi di gioco gli obiettivi risultano compiuti: si apre il debriefing
  -MelBriefing              apre il briefing della missione all'avvio
  -MelSganciaSulCompito     con -MelVolaAlCompito: passa sul punto e sgancia il carico (spoletta armata)
  -MelSganciaDopo=<s>       sgancia il carico dopo s secondi (spoletta armata)
  -MelBersaglio=<modello>   un bersaglio di Kestria fermo sotto il punto di partenza (autocarro, disturbatore…)
  -MelVentrale              parte con la telecamera ventrale
  -MelBersaglioAvanti=<m>   sposta quel bersaglio a est del punto di partenza (negativo: a ovest, davanti al drone)
  -MelColpiDiProva=<n>      n colpi dall'alto su quel bersaglio, per vedere danno ed effetti
  -MelColpiDopo=<s>         quei colpi partono dopo s secondi di gioco
  -MelAllarme=<s>           dopo s secondi un allarme nel punto del drone: i mezzi delle formazioni si disperdono
  -MelColpisciEdificio=<n>  n colpi dall'alto sull'edificio più vicino al drone
  -MelVolaAlCompito         con i comandi automatici: vola verso la zona del compito e la osserva
  -MelMadreArrivata         il drone madre parte già in orbita
  -MelMadreX=<m> -MelMadreY=<m>   centro dell'orbita del drone madre, in metri di mappa
  -MelRilascio=<s>          rilascio automatico dal drone madre dopo s secondi
  -MelEsposizione=<0–1>     valore di partenza dell'indice di esposizione del drone madre
  -MelProvaVideo=<0–1|2|3>  forza il degrado del video digitale (2 immagine ferma, 3 nessun segnale)
  -MelFotoVideo=<0–1|2|3>   immagine quando il video digitale arriva da solo a quel degrado, poi uscita

Il registro del gioco è game/Melchior/Saved/Logs/Melchior.log (righe "Melchior:").
FINE
  exit 0
fi
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
source "$HERE/ue_env.sh"
exec "${UE_ENV[@]}" "$UE_EDITOR" "$REPO/game/Melchior/Melchior.uproject" /Game/Maps/Zarevlia -game -windowed -ResX=1920 -ResY=1080 "$@"
