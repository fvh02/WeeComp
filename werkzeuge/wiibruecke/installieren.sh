#!/bin/sh
# Installiert die Wiimote-Brücke als Dienst (Raspberry Pi OS / Debian). Aufruf: sudo sh installieren.sh
set -e
cd "$(dirname "$0")"
command -v bluetoothctl >/dev/null || apt-get install -y bluez
install -D -m 755 wiibruecke.py /opt/wiibruecke/wiibruecke.py
install -m 644 wiibruecke.service /etc/systemd/system/wiibruecke.service
systemctl daemon-reload
systemctl enable --now bluetooth wiibruecke
echo "Wiimote-Brücke läuft. Rechnername: $(hostname).local"
