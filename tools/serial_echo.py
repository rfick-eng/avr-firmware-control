#!/usr/bin/env python3
"""Zeigt die serielle Ausgabe des Arduino an und protokolliert die Temperatur.

Aufruf (wie bisher):
    python tools/serial_echo.py COM3 9600

Zusätzlich, sobald Zeilen im Format des Kühlers kommen
("T=23.4C  NTC=650 (roh 652)  LDR=400 (roh 401)  Stufe=2"):
    --csv  messung.csv   alle Werte mit Zeitstempel (Tabellenkalkulation, Diagramme)
    --srt  messung.srt   Untertitel mit der Temperatur, zum Einfügen ins Video

Zeit 0 in CSV und SRT ist das Öffnen des Ports. Achtung: Das Öffnen setzt den
Arduino zurück (DTR), die ersten ca. 2 s kommen keine Messwerte.

Synchronisieren mit dem Video: Video zuerst starten, dann das Skript, und im
Bild kurz den Lichtsensor abdecken (weiße LED geht an, LDR fällt in der CSV).
Im Schnittprogramm die Untertitelspur auf diesen Moment verschieben.

Beenden mit Strg+C, die Dateien sind bis dahin vollständig geschrieben.
Benötigt pyserial:  python -m pip install pyserial
"""

import argparse
import csv
import re
import sys
import time
from datetime import datetime

import serial

# Ein Muster je Feld, damit fehlende Felder nicht die ganze Zeile verwerfen
FIELDS = {
    "temp_c":  re.compile(r"T=(-?\d+\.\d)C"),
    "ntc":     re.compile(r"NTC=(\d+)"),
    "ntc_roh": re.compile(r"NTC=\d+ \(roh (\d+)\)"),
    "ldr":     re.compile(r"LDR=(\d+)"),
    "ldr_roh": re.compile(r"LDR=\d+ \(roh (\d+)\)"),
    "stufe":   re.compile(r"Stufe=(\d+)"),
}
TEMP_INVALID = re.compile(r"T=--\.-C")


def parse(line):
    """Liest die Felder einer Kühler-Zeile; None, wenn es keine ist."""
    if not (FIELDS["temp_c"].search(line) or TEMP_INVALID.search(line)):
        return None
    values = {}
    for name, pattern in FIELDS.items():
        match = pattern.search(line)
        values[name] = match.group(1) if match else ""
    return values


def srt_time(seconds):
    """Sekunden als SRT-Zeitstempel HH:MM:SS,mmm."""
    ms = int(round(seconds * 1000))
    h, ms = divmod(ms, 3_600_000)
    m, ms = divmod(ms, 60_000)
    s, ms = divmod(ms, 1000)
    return f"{h:02}:{m:02}:{s:02},{ms:03}"


def subtitle_text(values):
    temp = f"{values['temp_c'].replace('.', ',')} °C" if values["temp_c"] else "Sensorfehler"
    return f"{temp}  |  Stufe {values['stufe']}" if values["stufe"] else temp


class SrtWriter:
    """Schreibt jeden Messwert als Untertitel, der bis zum nächsten Wert steht."""

    def __init__(self, file):
        self.file = file
        self.index = 0
        self.pending = None   # (start, text) des letzten, noch offenen Untertitels

    def add(self, t, text):
        self._flush(end=t)
        self.pending = (t, text)

    def close(self, t):
        self._flush(end=max(t, self.pending[0] + 0.5) if self.pending else t)

    def _flush(self, end):
        if self.pending is None:
            return
        start, text = self.pending
        self.index += 1
        self.file.write(f"{self.index}\n{srt_time(start)} --> {srt_time(end)}\n{text}\n\n")
        self.file.flush()
        self.pending = None


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("port", help="z. B. COM3")
    parser.add_argument("baud", type=int, nargs="?", default=9600)
    parser.add_argument("--csv", help="CSV-Datei für alle Messwerte")
    parser.add_argument("--srt", help="SRT-Untertiteldatei mit der Temperatur")
    args = parser.parse_args()

    csv_file = open(args.csv, "w", newline="", encoding="utf-8") if args.csv else None
    srt_file = open(args.srt, "w", encoding="utf-8") if args.srt else None
    csv_writer = None
    if csv_file:
        csv_writer = csv.writer(csv_file, delimiter=";")   # ; für deutsches Excel
        csv_writer.writerow(["zeit_s", "uhrzeit", *FIELDS.keys()])
    srt = SrtWriter(srt_file) if srt_file else None

    ser = serial.Serial(args.port, args.baud, timeout=1)
    start = time.monotonic()
    print(f"python echo script started ({args.port}, {args.baud} Baud)\n")

    try:
        while True:
            raw = ser.readline()
            if not raw:
                continue
            line = raw.decode("ISO-8859-1").rstrip("\r\n")
            print(line, flush=True)

            values = parse(line)
            if values is None:
                continue
            t = time.monotonic() - start
            if csv_writer:
                csv_writer.writerow([f"{t:.2f}".replace(".", ","),
                                     datetime.now().strftime("%H:%M:%S.%f")[:-3],
                                     *(v.replace(".", ",") for v in values.values())])
                csv_file.flush()
            if srt:
                srt.add(t, subtitle_text(values))
    except KeyboardInterrupt:
        print("key esc")
    finally:
        if srt:
            srt.close(time.monotonic() - start)
        for f in (csv_file, srt_file):
            if f:
                f.close()
        ser.close()
        print("done")


if __name__ == "__main__":
    main()
