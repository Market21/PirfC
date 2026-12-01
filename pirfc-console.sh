#!/bin/sh
# Menu interactif PirfC en SSH.
#
# Le pilotage web tourne normalement en service (pirfc.service) et
# occupe le MQTT et la radio. Ce script met le service en pause le
# temps de la session interactive, puis le relance à la sortie.
#
# Usage (depuis la racine du projet ou depuis n'importe où) :
#   ./pirfc-console.sh

set -e

SERVICE=pirfc
RACINE="$(cd "$(dirname "$0")" && pwd)"

cd "$RACINE"

if [ ! -x build/pirfc ]; then
    echo "Programme absent : compilez d'abord (cmake --build build)." >&2
    exit 1
fi

if systemctl is-active --quiet "$SERVICE"; then
    echo "Service $SERVICE mis en pause pour la session interactive."
    sudo systemctl stop "$SERVICE"
    trap 'sudo systemctl start "$SERVICE" && echo "Service $SERVICE relancé."' EXIT
fi

./build/pirfc
