#!/usr/bin/env bash
# Controlla che Unreal parta su questa macchina (processore senza AVX2): avvio senza grafica e uscita immediata.
set -uo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
source "$here/ue_env.sh"
[ -x "$UE_EDITOR_CMD" ] || { echo "Unreal non installato in $UE_ROOT"; exit 1; }
log="$UE_BASE/check_ue.log"
"${UE_ENV[@]}" timeout 300 "$UE_EDITOR_CMD" -unattended -nullrhi -nosplash -nop4 -stdout -ExecCmds="quit" > "$log" 2>&1
code=$?
echo "codice d'uscita: $code (log: $log)"
case $code in
  0) echo "avvio riuscito" ;;
  132) echo "ISTRUZIONE NON VALIDA: un componente richiede istruzioni che il processore non ha (probabilmente AVX2)" ;;
  124)
    # Senza progetto l'editor non esegue il comando di uscita: se il ciclo dei fotogrammi è partito, l'avvio è riuscito.
    if grep -a -q -E "^\[[^]]*\]\[ *[1-9][0-9]+\]" "$log"; then echo "avvio riuscito (ciclo dei fotogrammi in corso, fermato dopo 5 minuti)"
    else echo "nessun fotogramma in 5 minuti: controllare il log"; fi ;;
  *) echo "uscita anomala: controllare il log"; grep -i -m5 -E "error|fatal|illegal" "$log" ;;
esac
grep -i -m3 -E "cpu|avx|sse" "$log" || true
