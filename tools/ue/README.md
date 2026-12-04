# Unreal Engine 5.6 per Zarevlia FPV (Linux)

## La macchina

- Processore Xeon E5-2696 v2: SSE4.2 e AVX sì, **AVX2 e FMA no**. Unreal 5.x richiede di base SSE4.2, quindi l'editor dovrebbe partire; `check_ue.sh` lo verifica subito dopo l'installazione.
- RTX 3060 da 12 GB, driver NVIDIA 550, Vulkan funzionante; 94 GB di RAM; Debian 13 (glibc 2.41, kernel 6.12).
- Il disco di sistema è quasi pieno: motore, cache dei dati derivati e progetto vanno sul disco dati (`/media/randolph/Data/Epic`). La cache si sposta con `UE-LocalDataCachePath`, già impostato dagli script.

## Passi

1. **Download (con il proprio account Epic).** Dalla pagina Linux di Unreal Engine, scaricare la versione precompilata 5.6 per Linux (`Linux_Unreal_Engine_5.6.x.zip`) e salvarla in `/media/randolph/Data/Epic/`. L'accesso e l'accettazione della licenza spettano al titolare dell'account.
2. **Estrazione:** `tools/ue/install_ue.sh /media/randolph/Data/Epic/Linux_Unreal_Engine_5.6.x.zip` (controlla lo spazio, non sovrascrive un'installazione esistente).
3. **Controllo:** `tools/ue/check_ue.sh` avvia l'editor senza grafica e riconosce il caso "istruzione non valida" (codice 132), il sintomo di un componente compilato per AVX2.
4. **Avvio:** `tools/ue/run_editor.sh [progetto.uproject]`.

## Alternativa

Compilare dai sorgenti (GitHub, account collegato a Epic): permette di compilare senza AVX2 qualunque componente che lo richieda. Costa però ore di compilazione e circa 200 GB. Da usare solo se la versione precompilata non parte.

## Stato (2026-11-26)

- Installato **Unreal Engine 5.6.1** (`Linux_Unreal_Engine_5.6.1.zip`, 30,9 GB; 64 GB estratti) in `/media/randolph/Data/Epic/UE_5.6`.
- **Avvio verificato su questo processore senza AVX2**: motore inizializzato in 22 s, ciclo dei fotogrammi regolare per otto minuti, nessuna istruzione non valida.
- Il registro mostra tentativi falliti di inviare dati d'uso a Epic (nome del server non risolto dalla rete locale): senza conseguenze, da disattivare nelle impostazioni del progetto.
- **Cache e impostazioni utente di Unreal** (`~/.config/Epic`, compreso il server di cache Zen) spostate in `/media/randolph/Data/Epic/config-Epic`, con un collegamento al vecchio percorso: Unreal 5.6 tiene lì la cache dei dati derivati, che crescerebbe di molti GB sul disco di sistema.
- Progetto del gioco: [`game/Melchior`](../../game/Melchior/README.md).
