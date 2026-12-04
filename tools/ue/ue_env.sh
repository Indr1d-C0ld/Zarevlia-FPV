# Percorsi di Unreal Engine 5.6 per Zarevlia FPV. Tutto sul disco dati: quello di sistema è quasi pieno.
UE_BASE="${UE_BASE:-/media/randolph/Data/Epic}"
UE_ROOT="${UE_ROOT:-$UE_BASE/UE_5.6}"
UE_DDC="${UE_DDC:-$UE_BASE/DDC}"          # cache dei dati derivati (shader, texture compresse)
UE_EDITOR="$UE_ROOT/Engine/Binaries/Linux/UnrealEditor"
UE_EDITOR_CMD="$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd"
# Le variabili di Unreal con il trattino non si possono esportare in bash: si passano con env.
UE_ENV=(env "UE-LocalDataCachePath=$UE_DDC" "UE-SharedDataCachePath=")
