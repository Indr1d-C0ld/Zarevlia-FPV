#!/usr/bin/env bash
# Avvia l'editor (Vulkan) con la cache sul disco dati. Argomenti opzionali: percorso del progetto .uproject e altre opzioni.
here="$(cd "$(dirname "$0")" && pwd)"
source "$here/ue_env.sh"
exec "${UE_ENV[@]}" "$UE_EDITOR" "$@"
