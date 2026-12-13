#!/usr/bin/env python3
"""Wiimote-Brücke: koppelt echte Wiimotes per Bluetooth und reicht sie per UDP an WeeComp-Apps
auf dem Apple TV weiter. Läuft auf Linux mit BlueZ (z. B. Raspberry Pi), nur Python-Standardbibliothek.

Wiimote verbinden: 1 und 2 gleichzeitig drücken (oder die rote Sync-Taste). Die Brücke findet sie,
verbindet sie und zeigt mit der LED, auf welchem Platz sie liegt (LED 1 = Platz 0 …).
Protokoll: siehe runtime/tvos/WiimoteNetz.h
"""
import argparse
import re
import select
import socket
import subprocess
import threading
import time

STEUERPORT = 47100
PLATZPORT = 47110
PSM_STEUER, PSM_DATEN = 0x11, 0x13
NAMEN = ("Nintendo RVL-CNT-01",)  # auch RVL-CNT-01-TR (Wii Remote Plus)

plaetze = [None] * 4  # je Platz: Verbindung oder None
sperre = threading.Lock()


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


class Verbindung:
    """Eine gekoppelte Wiimote auf einem Platz: L2CAP-Interrupt-Kanal <-> UDP"""

    def __init__(self, platz, adresse, steuer, daten):
        self.platz, self.adresse = platz, adresse
        self.steuer, self.daten = steuer, daten
        self.udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.udp.bind(("0.0.0.0", PLATZPORT + platz))
        self.app = None  # Adresse der App, die gerade die Berichte bekommt
        self.offen = True
        self.led(platz)
        threading.Thread(target=self.lauf, daemon=True).start()

    def led(self, platz):
        # Ausgabebericht 0x11: LEDs, kurz Rumpeln als Rückmeldung
        try:
            self.daten.send(bytes([0xA2, 0x11, (0x10 << platz) | 0x01]))
            time.sleep(0.15)
            self.daten.send(bytes([0xA2, 0x11, 0x10 << platz]))
        except OSError:
            pass

    def lauf(self):
        try:
            while self.offen:
                bereit, _, _ = select.select([self.daten, self.udp], [], [], 5)
                if self.daten in bereit:
                    bericht = self.daten.recv(64)
                    if not bericht:
                        break
                    if self.app:
                        self.udp.sendto(bericht, self.app)
                if self.udp in bereit:
                    paket, absender = self.udp.recvfrom(64)
                    if paket == b"WBAN":
                        if self.app != absender:
                            log(f"Platz {self.platz}: App {absender[0]} übernimmt")
                        self.app = absender
                        self.udp.sendto(b"WBJA", absender)
                    elif paket == b"WBAB":
                        if self.app == absender:
                            self.app = None
                            self.led(self.platz)
                    elif paket[:1] == b"\xa2":
                        self.daten.send(paket)
        except OSError as e:
            log(f"Platz {self.platz}: {e}")
        self.schliessen()

    def schliessen(self):
        if not self.offen:
            return
        self.offen = False
        log(f"Platz {self.platz}: {self.adresse} getrennt")
        try:
            if self.app:
                self.udp.sendto(b"WBWEG", self.app)
        except OSError:
            pass
        for s in (self.daten, self.steuer, self.udp):
            try:
                s.close()
            except OSError:
                pass
        with sperre:
            if plaetze[self.platz] is self:
                plaetze[self.platz] = None


def verbinden(adresse):
    with sperre:
        if any(v and v.adresse == adresse for v in plaetze) or None not in plaetze:
            return
        platz = plaetze.index(None)
        plaetze[platz] = "reserviert"
    try:
        steuer = socket.socket(socket.AF_BLUETOOTH, socket.SOCK_SEQPACKET, socket.BTPROTO_L2CAP)
        steuer.settimeout(6)
        steuer.connect((adresse, PSM_STEUER))
        daten = socket.socket(socket.AF_BLUETOOTH, socket.SOCK_SEQPACKET, socket.BTPROTO_L2CAP)
        daten.settimeout(6)
        daten.connect((adresse, PSM_DATEN))
        steuer.settimeout(None)
        daten.settimeout(None)
    except OSError:
        with sperre:
            plaetze[platz] = None
        return
    v = Verbindung(platz, adresse, steuer, daten)
    with sperre:
        plaetze[platz] = v
    log(f"Platz {platz}: {adresse} verbunden")


def suchen():
    """Sucht dauerhaft nach Wiimotes im Kopplungsmodus und verbindet sie"""
    muster = re.compile(r"Device ((?:[0-9A-F]{2}:){5}[0-9A-F]{2}) (.+)$")
    while True:
        with sperre:
            frei = None in plaetze
        if not frei:
            time.sleep(2)
            continue
        try:
            aus = subprocess.run(["bluetoothctl", "--timeout", "4", "scan", "on"],
                                 capture_output=True, text=True, timeout=15).stdout
        except (OSError, subprocess.TimeoutExpired) as e:
            log("bluetoothctl:", e)
            time.sleep(5)
            continue
        gefunden = set()
        for zeile in aus.splitlines():
            m = muster.search(re.sub(r"\x1b\[[0-9;]*m", "", zeile))
            if m and m.group(2).startswith(NAMEN):
                gefunden.add(m.group(1))
        for adresse in gefunden:
            threading.Thread(target=verbinden, args=(adresse,), daemon=True).start()


def steuerung():
    """Beantwortet die Frage der App, welche Plätze belegt sind"""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("0.0.0.0", STEUERPORT))
    while True:
        paket, absender = s.recvfrom(64)
        if paket == b"WBHALLO":
            with sperre:
                belegt = [str(i) for i, v in enumerate(plaetze) if isinstance(v, Verbindung)]
            s.sendto(("WBLISTE " + " ".join(belegt)).encode(), absender)


def main():
    argparse.ArgumentParser(description=__doc__.splitlines()[0]).parse_args()
    subprocess.run(["bluetoothctl", "power", "on"], capture_output=True)
    threading.Thread(target=suchen, daemon=True).start()
    log(f"Wiimote-Brücke bereit, Steuerport {STEUERPORT}")
    steuerung()


if __name__ == "__main__":
    main()
