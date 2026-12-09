# avr-firmware-control

Modular hardware abstraction layer for the ATmega328P, written in C23
(`-std=gnu23`), with a temperature-controlled fan as reference application.

## Hardware

- Arduino board with ATmega328P at 16 MHz, on a breakout board
- NTC thermistor (10 kΩ assumed, B = 3950) to GND, 10 kΩ to 5 V, on A0
- LDR to 5 V, 10 kΩ to GND, on A1
- DC fan through an L293D: EN1 = D9 (OC1A, PWM), IN1 = D8, IN2 = D7
- Stage LEDs: D4 green, D3 yellow, D2 red; light LED (white): D13

Wiring: Fritzing sketch [`media/fritzing/avr-firmware-control.fzz`](media/fritzing/avr-firmware-control.fzz).

![Aufbau](media/aufbau.jpg)
![Breadboard view](media/fritzing/avr-firmware-control_Steckplatine.svg)

## Architecture

```
 app/      Reference application: fan and light control
   |
   +--> dsp/    Ring buffer, moving average, debounce, NTC conversion
   +--> bsp/    Board configuration (UART settings, baud rate)
   v
 hal/      Drivers: gpio, adc, uart, timer, led
   |
   v
 util/     status_t return codes, PRR clock-gating helpers
   |
   v
 ATmega328P registers (avr-libc)
```

The layers are not strictly one-way: `hal/uart.c` includes
`bsp/board_config.h` for the default baud rate, and `dsp/debounce` uses
`hal/gpio`.

`tools/` holds host-side Python scripts. `wip/` holds unfinished work (a Qt
GUI prototype, pin data) that is not part of the firmware build.

## Features

- **Timer driver** for Timer0, Timer1 (16 bit) and Timer2 behind one API
  of 12 functions (`hal/timer.h`).
  - Waveform modes come from one lookup table per timer, indexed by the WGM
    value from the datasheet: 8 / 16 / 8 entries, 27 valid modes, 5 reserved.
  - Prescaler tables: 1, 8, 64, 256, 1024 for Timer0/1; 1, 8, 32, 64, 128,
    256, 1024 for Timer2.
  - The WGM, prescaler and timer descriptor tables are in flash
    (`__flash`, falling back to plain `const` if the compiler lacks it).
  - `timer_set_frequency()` picks the smallest prescaler whose TOP fits and
    returns the frequency actually reached.
  - Compare output modes are checked against the datasheet tables, e.g.
    toggle on channel B in a PWM mode is rejected.
- **Ownership:** `timer_init()` claims a timer; a second claim returns
  `STATUS_ERR_BUSY`. Other calls on an unclaimed timer return
  `STATUS_ERR_STATE` until `timer_deinit()` releases it.
- **ISR dispatch:** all 10 timer interrupt vectors call a callback from a
  table (per timer and source: overflow, compare A/B, input capture on
  Timer1). `timer_attach_irq()` / `timer_detach_irq()` change callback and
  enable bit atomically.
- **PRR clock gating:** `timer_init()` switches the timer's clock on in PRR,
  `timer_deinit()` off. `timer_suspend()` / `timer_resume()` gate it while
  keeping the timer state.
- **Error model:** `status_t` (`util/status.h`) with 7 codes. Timer
  functions are `[[nodiscard]]`. GPIO, `ADC_poll()` and the UART transmit
  functions also return `status_t`; `ADC_init()` and `uart_init()` do not.
- **NTC conversion:** ADC value to 0.1 °C with the Beta equation
  (`dsp/ntc.c`, `float` and `logf`).

## Build and flash

Tested with:

| Tool      | Version                        |
|-----------|--------------------------------|
| avr-gcc   | 16.1.0                         |
| avr-libc  | 2.3.2                          |
| GNU Make  | 4.4.1 (MSYS2 on Windows 11)    |
| avrdude   | 8.2                            |

The code needs a compiler that accepts `-std=gnu23` (GCC 14 or newer); only
16.1.0 was tested. The Makefile uses `mkdir -p` and `rm -rf`, so on Windows
run it from an MSYS2 or Git Bash shell.

```sh
make                 # build/main.hex
make size            # avr-size of build/main.elf
make flash           # avrdude -c arduino -P COM3
make clean
```

By default the tools are taken from `GCC_DIR=/d/avr-gcc/bin` (the author's
install). To use the tools on your `PATH` and another serial port:

```sh
make GCC_DIR=
make flash GCC_DIR= PORT=/dev/ttyUSB0
```

`make`, `make size` and `make GCC_DIR=` were run on Windows. `make flash`
was only checked as a dry run (`make -n flash`). Linux was not tested.

## API examples

Timer1 as 1 kHz Fast PWM on D9, as in `app/main.c`
(f = 16 MHz / (1 · (15999 + 1)) = 1000 Hz):

```c
uint32_t hz;
if (timer_init(HAL_TIMER_1) != STATUS_OK) { /* claimed or invalid */ }
(void)timer_set_mode(HAL_TIMER_1, TIMER_MODE_FAST_PWM, TIMER_TOP_ICR1);
(void)timer_set_frequency(HAL_TIMER_1, 1000, &hz);  // prescaler 1, TOP 15999, hz = 1000
(void)timer_set_duty(HAL_TIMER_1, TIMER_CH_A, 13175); // 210 * 15999 / 255
(void)timer_set_channel(HAL_TIMER_1, TIMER_CH_A, TIMER_COM_CLEAR);
(void)timer_start(HAL_TIMER_1, 0);                  // 0 = prescaler from set_frequency
```

The output is high for 13176 of 16000 ticks per period (82.4 %).

Ownership:

```c
(void)timer_init(HAL_TIMER_2);
status_t s = timer_init(HAL_TIMER_2);   // STATUS_ERR_BUSY
(void)timer_deinit(HAL_TIMER_2);        // released, can be claimed again
```

NTC conversion:

```c
static const ntc_params_t ntc = { 10000.0f, 10000.0f, 25.0f, 3950.0f };
int16_t t_dc;
if (ntc_to_decicelsius(&ntc, adc_value, &t_dc) == STATUS_OK) {
  // t_dc = 234 means 23.4 °C
}
```

## Reference application

`app/main.c` runs a loop of about 100 ms (`_delay_ms(100)` plus run time):

- Reads NTC and LDR, 8 ADC samples each, then a moving average over the
  last 16 (NTC) or 8 (LDR) passes.
- Converts the NTC value to °C and picks one of 4 stages (thresholds
  25 / 27 / 29 °C, hysteresis 0.5 °C). It steps up at once and steps down only after a
  lower stage has been enough for 100 passes (about 10 s).
- Fan PWM per stage: 0, 0, 210, 255 of 255, at 1 kHz. Starting from
  standstill the fan gets 300 ms at full power first.
- An NTC reading outside 20..1000, an ADC timeout or a failed temperature
  conversion selects the highest stage (full cooling).
- Stage LEDs show the stage as a bar; the white LED switches on in the dark
  (LDR hysteresis 400 / 480).
- About every 500 ms it sends one line at 9600 baud, 8N1:
  `T=<temp>C  NTC=<avg> (roh <raw>)  LDR=<avg> (roh <raw>)  Stufe=<0..3>`,
  e.g. `T=23.0C  NTC=535 (roh 536) ... Stufe=0`.
  The NTC parameters are defaults (10 kΩ, B = 3950), not calibrated against
  a reference thermometer.
- If a timer call for the fan fails, `check()` switches the fan off and
  stops the program.

### Python tools

- `tools/serial_echo.py PORT [BAUD] [--csv FILE] [--srt FILE]` prints the
  serial output. For lines in the format above it can write a CSV file
  (`;` separated, decimal comma) and an SRT subtitle file with the
  temperature. Needs `pyserial`. The line parser was tested offline against
  the format above, not against a running board.
- `tools/serial_plot.py` expects raw 2-byte binary values. The current
  firmware sends text, so it does not work with this firmware.

## Size

Measured on 2026-12-09 with avr-gcc 16.1.0, avr-libc 2.3.2, `-Os`,
`--gc-sections`, application as committed (`DEMO_LOOP 0`):

| Section | Bytes |
|---------|-------|
| text    | 8424  |
| data    | 110   |
| bss     | 56    |

- Flash: 8534 B (text + data), 26 % of 32 KiB.
- Static RAM: 166 B (data + bss), 8 % of 2 KiB.
- Not counted by `avr-size`: the two ring buffers on the heap, 84 B by
  calculation (14 B header + 2 B per entry + 2 B malloc header per block),
  and the stack.

## Tests and limitations

There are no automated tests, no host tests and no CI. Testing is manual,
on the hardware described above: flashing, then reading the UART log. Error paths such as
`STATUS_ERR_BUSY` or ADC timeouts have not been tested systematically.

Known limitations:

- `buffer_create()` does not check the result of `malloc`. If it fails, the
  function writes through a NULL pointer before `main()` can check it.
- `uart_init()` and `ADC_init()` return `void`; invalid settings are not
  reported.
- The application ignores the `status_t` results of the GPIO calls;
  `debounce()` ignores the result of `GPIO_read_pin()`.
- The build gives 29 warnings with `-Wconversion -Wshadow` (18 in
  `hal/uart.c`, 9 in `dsp/buffer.c` and `dsp/filter.c`, 1 in `hal/adc.c`,
  1 unused function in `hal/timer.c`).
- GPIO functions are not interrupt-safe (read-modify-write on the port
  registers).
- `timer_set_frequency()` on a running timer: a new prescaler only takes
  effect at the next `timer_start()`.
- There is no `timer_get_top()`; the application recomputes TOP itself.
- Timer2 asynchronous mode and the external clock inputs T0/T1 are not
  supported. UART MSPIM mode is not functional.

## Repository layout and origin

```
app/  bsp/  hal/  dsp/  util/   firmware sources
tools/                          host-side Python scripts
datasheets/                     ATmega328P datasheet
wip/                            unfinished: Qt GUI prototype, pin data
```

The project started from course exercises (12/2025 to 01/2026). They are
kept locally in `legacy/` and are not part of this repository. The course
provided a prebuilt UART library (`libdebug_uart.a`); `hal/uart.c` replaced
it in commit 74d89fb.
