#!/bin/bash
# Compile, and upload too if a serial port is given: ./build.sh [/dev/cu.usbmodemXXXX]
set -euo pipefail
cd "$(dirname "$0")"

CLI="$(command -v arduino-cli || echo "/Applications/Arduino IDE.app/Contents/Resources/app/lib/backend/resources/arduino-cli")"
CONFIG="$HOME/.arduinoIDE/arduino-cli.yaml"
FQBN="esp32:esp32:esp32s3:UploadSpeed=921600,USBMode=hwcdc,CDCOnBoot=cdc,MSCOnBoot=default,DFUOnBoot=default,UploadMode=default,CPUFreq=240,FlashMode=qio,FlashSize=4M,PartitionScheme=default,DebugLevel=none,PSRAM=disabled,LoopCore=1,EventsCore=1,EraseFlash=none,JTAGAdapter=default,ZigbeeMode=default"

args=(compile -b "$FQBN" --build-path "$PWD/build")
[ -f "$CONFIG" ] && args+=(--config-file "$CONFIG")
[ $# -gt 0 ] && args+=(--upload -p "$1")
"$CLI" "${args[@]}" .
