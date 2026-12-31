#!/bin/bash
# Quita la pagina del 2C23T de la Raspberry. Tus registros guardados no se tocan.
set -euo pipefail

SERVICIO=osciloscopio-2c23t
[ "$(id -u)" != 0 ] || { echo "Ejecutalo con tu usuario normal, sin sudo." >&2; exit 1; }
sudo systemctl disable --quiet --now $SERVICIO 2>/dev/null || true
sudo rm -f /etc/systemd/system/$SERVICIO.service /etc/udev/rules.d/99-2c23t.rules
sudo rm -rf /opt/$SERVICIO
sudo systemctl daemon-reload
sudo udevadm control --reload 2>/dev/null || true
rm -f "$HOME/.local/share/applications/$SERVICIO.desktop"
ESCRITORIO=$(xdg-user-dir DESKTOP 2>/dev/null || true)
if [ -n "$ESCRITORIO" ]; then rm -f "$ESCRITORIO/$SERVICIO.desktop"; fi
echo "Quitado. Los registros siguen en $HOME/osciloscopio-registros"
