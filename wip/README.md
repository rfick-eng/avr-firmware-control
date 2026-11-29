# Work in progress

Geplant, aber noch nicht fertig oder nicht angebunden. Wird nicht von der Firmware gebaut.

| Inhalt | Zweck |
|---|---|
| `GUI/gui/` | Qt/QML-Oberfläche (Pinout, UART, ADC, Timer), später Konfiguration der Firmware per GUI |
| `pindata/` | Pin-Koordinaten für die Pinout-Ansicht der GUI (`pins.txt` → `pins.json`) |
| `Pinmap.hs` | Haskell-Tool: erzeugt `pindata/pins.json` aus `pindata/pins.txt`. Innerhalb von `wip/` starten (sucht den Ordner mit `GUI`) |
| `timeQueue.c/.h` | Zeitgesteuerte Task-Queue, noch nicht in die HAL eingebunden |
