#!/bin/bash
# Instala la pagina del 2C23T en la Raspberry y la deja encendida siempre.
# Uso:  bash instalar.sh          (quitar todo: bash desinstalar.sh)
set -euo pipefail

SERVICIO=osciloscopio-2c23t
DESTINO=/opt/$SERVICIO
UNIDAD=/etc/systemd/system/$SERVICIO.service
REGLAS=/etc/udev/rules.d/99-2c23t.rules
AQUI=$(cd "$(dirname "$0")" && pwd)

fallo() { echo "No se pudo instalar: $1" >&2; exit 1; }
trap 'fallo "fallo el paso de la linea $LINENO."' ERR

[ "$(id -u)" != 0 ] || fallo "ejecutalo con tu usuario normal, sin sudo."
command -v python3 >/dev/null || fallo "falta python3 (sudo apt install python3)."
command -v systemctl >/dev/null || fallo "este sistema no usa systemd."
python3 -c 'import sys; sys.exit(sys.version_info < (3, 7))' || fallo "hace falta Python 3.7 o mas nuevo."

echo "La Raspberry puede pedir la clave de tu usuario."
sudo -v

# Una instalacion anterior conserva su puerto. Si no, el primero libre.
PUERTO=$(sed -n 's/^ExecStart=.* --web \([0-9]*\).*/\1/p' "$UNIDAD" 2>/dev/null || true)
sudo systemctl stop $SERVICIO 2>/dev/null || true
if [ -z "$PUERTO" ]; then
    PUERTO=$(python3 - <<'PY'
import socket
for port in (8080, 8081, 8088, 8181, 8282):
    with socket.socket() as s:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        try:
            s.bind(("0.0.0.0", port))
        except OSError:
            continue
        print(port)
        break
PY
)
    [ -n "$PUERTO" ] || fallo "los puertos 8080, 8081, 8088, 8181 y 8282 estan ocupados."
fi

sudo install -d "$DESTINO" "$DESTINO/web"
sudo install -m 644 "$AQUI"/{server,link,measure,demo}.py "$DESTINO/"
sudo install -m 644 "$AQUI"/web/* "$DESTINO/web/"

# El puerto serie es solo para la pagina, y su disco no se abre solo en el escritorio.
sudo install -d "$(dirname "$REGLAS")"
sudo tee "$REGLAS" >/dev/null <<'REGLA'
ACTION=="remove", GOTO="fin"
SUBSYSTEM=="tty", ATTRS{idVendor}=="2e3c", ATTRS{idProduct}=="5720", GROUP="dialout", MODE="0660", ENV{ID_MM_PORT_IGNORE}="1"
SUBSYSTEM=="usb", ENV{DEVTYPE}=="usb_device", ATTR{idVendor}=="2e3c", ATTR{idProduct}=="5720", ENV{ID_MM_DEVICE_IGNORE}="1"
SUBSYSTEM=="block", ATTRS{idVendor}=="2e3c", ATTRS{idProduct}=="5720", ENV{UDISKS_IGNORE}="1"
LABEL="fin"
REGLA

sudo tee "$UNIDAD" >/dev/null <<UNIT
[Unit]
Description=Osciloscopio y generador 2C23T en el navegador
After=network.target

[Service]
User=$(id -un)
SupplementaryGroups=dialout
ExecStart=/usr/bin/env python3 $DESTINO/server.py --web $PUERTO
Restart=always
RestartSec=2
NoNewPrivileges=yes
PrivateTmp=yes
ProtectSystem=full

[Install]
WantedBy=multi-user.target
UNIT

sudo udevadm control --reload 2>/dev/null || true
sudo udevadm trigger --subsystem-match=usb --subsystem-match=tty --subsystem-match=block 2>/dev/null || true
sudo systemctl daemon-reload
sudo systemctl enable --quiet $SERVICIO
sudo systemctl restart $SERVICIO

# Icono para la pantalla de la Raspberry, si tiene escritorio.
URL=http://localhost:$PUERTO
ABRIR="xdg-open $URL"
for navegador in chromium chromium-browser; do
    if command -v $navegador >/dev/null; then ABRIR="$navegador --app=$URL"; break; fi
done
if command -v xdg-open >/dev/null; then
    ICONO=$HOME/.local/share/applications/$SERVICIO.desktop
    mkdir -p "$(dirname "$ICONO")"
    printf '%s\n' '[Desktop Entry]' Type=Application 'Name=Osciloscopio 2C23T' "Exec=$ABRIR" \
        Icon=utilities-system-monitor Terminal=false 'Categories=Science;Electronics;' > "$ICONO"
    ESCRITORIO=$(xdg-user-dir DESKTOP 2>/dev/null || true)
    if [ -d "$ESCRITORIO" ] && [ "$ESCRITORIO" != "$HOME" ]; then install -m 755 "$ICONO" "$ESCRITORIO/"; fi
fi

for _ in $(seq 20); do
    if python3 -c "import urllib.request as u; u.urlopen('$URL', timeout=2)" 2>/dev/null; then
        echo
        echo "Listo. Abre en el navegador:"
        echo "  En la Raspberry:       $URL"
        for ip in $(hostname -I 2>/dev/null); do
            case $ip in *:*|172.1[7-9].*) ;; *) echo "  En el celular o la PC: http://$ip:$PUERTO" ;; esac
        done
        exit 0
    fi
    sleep 0.5
done
sudo journalctl -u $SERVICIO -n 15 --no-pager >&2 || true
fallo "la pagina no arranco. El motivo esta en las lineas de arriba."
