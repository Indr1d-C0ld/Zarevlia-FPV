# Melchior Input — comandi di volo

Nucleo C++20 dei comandi previsti dalla specifica [`design/03_modello_di_volo.md`](../design/03_modello_di_volo.md)
(sezione 5, approvata): gamepad **TRUST GXT 542 Muta** come predefinito e radiocomandi reali via USB. Il nucleo
riceve assi e pulsanti grezzi, in Unreal da SDL3, ed è indipendente dal sistema di input.

```bash
cmake -S input -B input/build -G Ninja && cmake --build input/build && input/build/melinput_tests
```

## Cosa fa

- **Riconoscimento**: radiocomandi e ricevitori USB noti per VID/PID (firmware aperti in modalità joystick, joystick STM32 e altri), poi per nome; gamepad standard dal sistema di input.
- **Calibrazione** del radiocomando: estremi e centro per asse (il gas non ha centro), corse asimmetriche riportate a −1..1.
- **Modi 1–4** sul gamepad, **ordine dei canali** AETR, TAER, AERT, RETA sul radiocomando.
- **Zona morta radiale** per levetta e **curva** (oltre ai rates del controllore); il gas non passa per la zona morta.
- **Gas a molla con frizione** (centro = hovering; in QUOTA e POSIZIONE centro = velocità verticale nulla), con **innesto** dopo l'armamento: il gas resta al minimo finché la levetta non passa sopra il centro, così il drone non decolla da solo.
- **Azioni con conferma** sul gamepad:
  - armamento: grilletto sinistro tenuto 1 s con il gas in basso; una pressione da armati disarma subito;
  - spoletta: Back + Start tenuti 0,5 s;
  - sgancio: grilletto destro, solo con la spoletta armata;
  - modalità a ciclo, tartaruga, telecamera, profilo OSD, canale VTX, cicalino, stazione di terra.
- **Interruttori** del radiocomando a 2 e 3 posizioni: armamento su CH5 (va visto spento almeno una volta all'accensione), modalità su CH6, spoletta su CH7, sgancio su CH8.
- **Dispositivo perso**: il controllore di volo vede il collegamento assente e scatta il failsafe.
- **Profili per dispositivo** in testo leggibile, salvati e ricaricati.
- **Ponte verso il simulatore** (`flight_bridge`): `PilotInput` del controllore, con la stima del gas di hovering.

## Da fare

- Backend SDL3 in Unreal e verifica con il TRUST GXT 542 vero: si presenta come gamepad standard o come HID generico? Su questa macchina non c'è un dispositivo collegato, e l'utente non è nel gruppo `input`.
- Prova con un radiocomando reale.
