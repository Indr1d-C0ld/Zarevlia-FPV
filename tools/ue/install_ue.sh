#!/usr/bin/env bash
# Estrae l'archivio di Unreal Engine 5.6 per Linux scaricato dal sito di Epic (con il proprio account).
# Uso: tools/ue/install_ue.sh /percorso/Linux_Unreal_Engine_5.6.x.zip
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
source "$here/ue_env.sh"
zip="${1:?indicare il percorso del file zip scaricato}"
[ -f "$zip" ] || { echo "archivio non trovato: $zip"; exit 1; }
need_gb=$(( $(stat -c %s "$zip") * 3 / 1024 / 1024 / 1024 + 20 ))
free_gb=$(df -BG --output=avail "$UE_BASE" 2>/dev/null | tail -1 | tr -dc 0-9 || echo 0)
mkdir -p "$UE_BASE" "$UE_DDC"
echo "spazio libero su $UE_BASE: ${free_gb} GB (servono circa ${need_gb} GB)"
[ "${free_gb:-0}" -ge "$need_gb" ] || { echo "spazio insufficiente"; exit 1; }
if [ -e "$UE_ROOT" ]; then echo "esiste già $UE_ROOT: non lo sovrascrivo"; exit 1; fi
tmp="$UE_BASE/.estrazione"
rm -rf "$tmp"; mkdir -p "$tmp"
echo "estrazione in corso (può richiedere decine di minuti)…"
unzip -q "$zip" -d "$tmp"
# L'archivio contiene una cartella con Engine/ dentro, oppure Engine/ direttamente.
src="$tmp"
[ -d "$src/Engine" ] || src="$(dirname "$(find "$tmp" -maxdepth 3 -type d -name Engine | head -1)")"
[ -d "$src/Engine" ] || { echo "struttura dell'archivio non riconosciuta"; exit 1; }
mv "$src" "$UE_ROOT"
rm -rf "$tmp"
chmod +x "$UE_ROOT/Engine/Binaries/Linux/"* 2>/dev/null || true
echo "installato in $UE_ROOT"
