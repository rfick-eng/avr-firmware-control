# Work in progress

Geplant, aber noch nicht fertig oder nicht angebunden. Wird nicht von der Firmware gebaut.

| Inhalt | Zweck |
|---|---|
| `GUI/gui/` | Qt/QML-Oberfläche (Pinout, UART, ADC, Timer), später Konfiguration der Firmware per GUI |
| `pindata/` | Pin-Koordinaten für die Pinout-Ansicht der GUI (`pins.txt` → `pins.json`) |
| `Pinmap.hs` | Haskell-Tool: erzeugt `pindata/pins.json` aus `pindata/pins.txt`. Innerhalb von `wip/` starten (sucht den Ordner mit `GUI`) |
| `timeQueue.c/.h` | Zeitgesteuerte Task-Queue, noch nicht in die HAL eingebunden |

## Später, eigene Platine

- **Timer2 asynchron (`ASSR.AS2`, 32,768-kHz-Uhrenquarz):** auf dem Arduino Uno nicht möglich, weil TOSC1/TOSC2 = XTAL1/XTAL2 (PB6/PB7) den 16-MHz-Systemtakt führen. Braucht internen RC-Oszillator (Fuses, `F_CPU`) und einen Uhrenquarz. `timer_init` schaltet Timer2 bis dahin immer synchron.
