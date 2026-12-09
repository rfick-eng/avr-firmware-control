// Automatischer Kühler: Thermistor steuert den Lüfter (L293D, Kanal 1),
// LEDs zeigen den Temperaturbereich, die weiße LED leuchtet bei Dunkelheit.
//
// Ablauf, ohne feste Schwellen, misst sich jeden Zyklus neu:
//  - Lüfter aus: Temperatur steigt. Kommt eine Weile kein neuer Höchstwert,
//    ist das "rot": Lüfter an.
//  - Lüfter an: Temperatur fällt. Kommt eine Weile kein neuer Tiefstwert,
//    ist das "grün": Lüfter aus. So entsteht eine Endlosschleife.
//  - Die LEDs zeigen die Lage zwischen letztem Tiefst- und Höchstwert:
//    unteres Drittel grün, mittleres gelb, oberes rot.
//  - Erster Zyklus (Ruhe, Test): alle drei LEDs blinken.
//
// Sensorwerte werden über einen Ringpuffer (buffer.h) und einen gleitenden
// Mittelwert (filter.h) geglättet, Messwerte gehen per UART raus.
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <util/delay.h>
#include "status.h"
#include "gpio.h"
#include "timer.h"
#include "adc.h"
#include "uart.h"
#include "board_config.h"
#include "buffer.h"
#include "filter.h"
#include "ntc.h"

//------------------- Einstellungen -------------------
// Thermistor nach GND, 10 kOhm nach 5 V: je WÄRMER, desto KLEINER der ADC-Wert.
// Thermistor-Daten. Standardwerte: 10-kOhm-NTC, B = 3950, 10 kOhm Vorwiderstand.
// Kalibrieren: r_nominal so anpassen, dass T im Log mit einem
// Referenzthermometer übereinstimmt.
static const ntc_params_t NTC_PARAMS = {
  .r_series  = 10000.0f,
  .r_nominal = 10000.0f,
  .t_nominal = 25.0f,
  .beta      = 3950.0f,
};
// Sensorfehler am ADC-Rohwert (0..1023)
#define NTC_MIN         20    // darunter: Kurzschluss
#define NTC_MAX         1000  // darüber: Leitung offen

// Zyklus, in Durchläufen zu je ca. 100 ms
#define PHASE_MIN       30    // 3 s: jede Phase läuft mindestens so lange
#define PHASE_STABLE    50    // 5 s ohne neuen Extremwert: Phase beenden
#define PHASE_MAX       300   // 30 s: spätestens dann umschalten

// LDR nach 5 V, 10 kOhm nach GND: je DUNKLER, desto KLEINER der Wert
#define DARK_ON         400   // abgeglichen: dunkel ca. 300, hell 600-700
#define DARK_OFF        480

#define PWM_HZ          1000UL  // L293D ist laut Datenblatt nur bis ca. 5 kHz ausgelegt
#define SPEED_MAX       255
#define SAMPLES         8     // ADC-Messungen pro Durchlauf (gegen PWM-Störungen)
#define NTC_WINDOW      16    // gleitender Mittelwert über 16 Durchläufe = 1,6 s
#define LDR_WINDOW      8     // 0,8 s
#define LOOP_MS         100

//------------------- Pins -------------------
static const gpio_id_t EN1_PIN = { GPIO_PORT_B, GPIO_PIN_Px1 }; // D9, OC1A
static const gpio_id_t IN1_PIN = { GPIO_PORT_B, GPIO_PIN_Px0 }; // D8
static const gpio_id_t IN2_PIN = { GPIO_PORT_D, GPIO_PIN_Px7 }; // D7

// Temperaturbereiche, Index = zone_t
typedef enum : uint8_t { ZONE_NONE, ZONE_GREEN, ZONE_YELLOW, ZONE_RED } zone_t;
static const gpio_id_t zone_led[] = {
  [ZONE_GREEN]  = { GPIO_PORT_D, GPIO_PIN_Px4 },   // D4 grün
  [ZONE_YELLOW] = { GPIO_PORT_D, GPIO_PIN_Px3 },   // D3 gelb
  [ZONE_RED]    = { GPIO_PORT_D, GPIO_PIN_Px2 },   // D2 rot
};
static const gpio_id_t LIGHT_LED = { GPIO_PORT_B, GPIO_PIN_Px5 }; // D13 weiß

#define NTC_CHANNEL     ADC0    // A0
#define LDR_CHANNEL     ADC1    // A1

//------------------- Zustand -------------------
static uint16_t pwm_top;        // TOP von Timer1, passend zu PWM_HZ
static bool     fan_on;
static zone_t   zone;
static buffer_t ntc_history;
static buffer_t ldr_history;

//------------------- Lüfter -------------------
// EN1 vom Timer trennen und auf LOW legen. Wirkt auch ohne initialisierten Timer.
static status_t motor_off(void){
  GPIO_set_pin_low(EN1_PIN);
  return timer_set_channel(HAL_TIMER_1, TIMER_CH_A, TIMER_COM_DISCONNECTED);
}

static status_t motor_init(void){
  // Zuerst Motor sicher aus: PORT-Bits sind nach Reset 0, Ausgang ist sofort LOW
  GPIO_set_pin_low(EN1_PIN);
  GPIO_set_output(EN1_PIN);
  GPIO_set_pin_low(IN2_PIN);
  GPIO_set_output(IN2_PIN);
  GPIO_set_pin_high(IN1_PIN);      // feste Drehrichtung vorwärts
  GPIO_set_output(IN1_PIN);

  status_t s = timer_init(HAL_TIMER_1);
  if (s != STATUS_OK) return s;

  s = timer_set_mode(HAL_TIMER_1, TIMER_MODE_FAST_PWM, TIMER_TOP_ICR1);
  if (s != STATUS_OK) return s;

  uint32_t actual_hz;
  s = timer_set_frequency(HAL_TIMER_1, PWM_HZ, &actual_hz);
  if (s != STATUS_OK) return s;
  // timer_set_frequency liefert TOP nicht zurück: Prescaler 1, Fast PWM
  pwm_top = (uint16_t)(F_CPU / actual_hz - 1u);

  return timer_start(HAL_TIMER_1, 0);   // 0 = prescaler from timer_set_frequency
}

// speed: 0 (aus) ... 255
static status_t motor_set(uint8_t speed){
  if (speed == 0) return motor_off();

  const uint16_t duty = (uint16_t)((uint32_t)speed * pwm_top / SPEED_MAX);
  status_t s = timer_set_duty(HAL_TIMER_1, TIMER_CH_A, duty);
  if (s != STATUS_OK) return s;

  return timer_set_channel(HAL_TIMER_1, TIMER_CH_A, TIMER_COM_CLEAR);
}

// Fehler: Motor aus und stehen bleiben
static void check(status_t s){
  if (s == STATUS_OK) return;
  (void)motor_off();
  while (1) {}
}

// Lüfter an (volle Leistung) oder aus; schreibt die Hardware nur bei Änderung
static void fan_set(bool on){
  if (on == fan_on) return;
  check(motor_set(on ? SPEED_MAX : 0));
  fan_on = on;
}

//------------------- LEDs -------------------
static void led_write(gpio_id_t led, bool on){
  if (on) GPIO_set_pin_high(led);
  else    GPIO_set_pin_low(led);
}

static void leds_init(void){
  for (uint8_t z = ZONE_GREEN; z <= ZONE_RED; z++) GPIO_set_output(zone_led[z]);
  GPIO_set_output(LIGHT_LED);
}

// Genau die LED des Bereichs an; ZONE_NONE = alle aus
static void show_zone(zone_t z){
  for (uint8_t i = ZONE_GREEN; i <= ZONE_RED; i++) led_write(zone_led[i], i == z);
}

// Während der Kalibrierung blinken alle drei LEDs (je 0,5 s an/aus)
static void show_calibrating(uint16_t loop){
  const bool on = (loop / 5u) % 2u == 0;
  for (uint8_t i = ZONE_GREEN; i <= ZONE_RED; i++) led_write(zone_led[i], on);
}

//------------------- Sensoren -------------------
// Mittelwert aus SAMPLES Messungen, dämpft Störungen vom Motor
static status_t adc_average(adc_channel_t ch, uint16_t *result){
  uint16_t sum = 0;
  for (uint8_t i = 0; i < SAMPLES; i++){
    uint16_t v;
    status_t s = ADC_poll(ch, &v);
    if (s != STATUS_OK) return s;
    sum = (uint16_t)(sum + v);
  }
  *result = sum / SAMPLES;
  return STATUS_OK;
}

// Misst einen Sensor und glättet über die letzten Durchläufe.
// raw:    Mittel der SAMPLES Messungen dieses Durchlaufs (für die Fehlererkennung)
// smooth: gleitender Mittelwert der letzten Werte im Verlauf (für die Regelung)
// Rückgabe false: Messung fehlgeschlagen oder noch kein Wert im Verlauf.
static bool sensor_read(adc_channel_t ch, buffer_t history,
                        uint16_t *raw, uint16_t *smooth){
  const bool ok = adc_average(ch, raw) == STATUS_OK;
  if (ok) buffer_insert(history, *raw);

  // Nur über vorhandene Werte mitteln: kein INVALID_VAL, keine Division durch 0
  const uint16_t n = buffer_getlen(history);
  if (n > 0) *smooth = filter_moving_average(history, n);
  return ok && n > 0;
}

typedef struct {
  bool     ok;       // gültige Temperatur in t_dc
  uint16_t raw;      // ADC-Mittel dieses Durchlaufs
  uint16_t smooth;   // gleitender Mittelwert
  int16_t  t_dc;     // Temperatur in 0,1 °C
} reading_t;

// Sensorfehler werden am Rohwert erkannt, die Temperatur kommt aus dem geglätteten Wert
static reading_t read_ntc(void){
  reading_t r = {0};
  const bool sensor_ok = sensor_read(NTC_CHANNEL, ntc_history, &r.raw, &r.smooth)
                         && r.raw >= NTC_MIN && r.raw <= NTC_MAX;
  r.ok = sensor_ok && ntc_to_decicelsius(&NTC_PARAMS, r.smooth, &r.t_dc) == STATUS_OK;
  return r;
}

//------------------- Ausgabe -------------------
// Temperatur in 0,1 °C als "23.4" (ohne printf/float)
static void print_temp(int16_t t_dc){
  char text[6];
  if (t_dc < 0){
    (void)uart_print("-");
    t_dc = (int16_t)-t_dc;
  }
  utoa((unsigned)t_dc / 10u, text, 10);
  (void)uart_print(text);
  (void)uart_print(".");
  utoa((unsigned)t_dc % 10u, text, 10);
  (void)uart_print(text);
}

static void print_value(const char *label, uint16_t value){
  char text[6];
  utoa(value, text, 10);
  (void)uart_print(label);
  (void)uart_print(text);
}

static void print_temp_label(const char *label, int16_t t_dc){
  (void)uart_print(label);
  print_temp(t_dc);
  (void)uart_print("C");
}

//------------------- Ein Durchlauf -------------------
// Gemeinsamer Rest jedes Durchlaufs: Licht, Log alle ca. 500 ms, Wartezeit.
// phase steht vor jeder Logzeile, z. B. "Ruhe ", leer im Betrieb.
// Format wird von tools/serial_echo.py gelesen: "T=23.4C  NTC=..."
static void finish_loop(const char *phase, const reading_t *ntc){
  static bool    dark  = false;
  static uint8_t ticks = 0;
  uint16_t ldr_raw = 0, ldr = 0;

  if (sensor_read(LDR_CHANNEL, ldr_history, &ldr_raw, &ldr)){
    if (ldr < DARK_ON)       dark = true;
    else if (ldr > DARK_OFF) dark = false;
    led_write(LIGHT_LED, dark);
  }

  if (++ticks >= 5){
    ticks = 0;
    (void)uart_print(phase);
    if (ntc->ok) print_temp_label("T=", ntc->t_dc);
    else         (void)uart_print("T=--.-C");
    print_value("  NTC=", ntc->smooth);
    print_value(" (roh ", ntc->raw);
    print_value(")  LDR=", ldr);
    print_value(" (roh ", ldr_raw);
    (void)uart_print(")");
    print_value("  Stufe=", zone);
    print_value("  Luefter=", fan_on);
    (void)uart_print("\r\n");
  }

  _delay_ms(LOOP_MS);
}

//------------------- Zyklus -------------------
// Bereich der aktuellen Temperatur zwischen letztem Tiefst- und Höchstwert
static zone_t zone_of(int16_t t, int16_t bottom, int16_t top){
  const int16_t third = (int16_t)((top - bottom) / 3);
  if (third <= 0)            return fan_on ? ZONE_RED : ZONE_GREEN;
  if (t >= top - third)      return ZONE_RED;
  if (t <= bottom + third)   return ZONE_GREEN;
  return ZONE_YELLOW;
}

//------------------- Hauptprogramm -------------------
int main(void){
  check(motor_init());
  leds_init();
  ADC_init();

  uart_config_t uart = get_config()->uart;
  uart_init(&uart);

  // Verläufe für die Glättung. Heap je Puffer: 14 Byte Verwaltung + 2 * Fenster,
  // plus 2 Byte malloc-Kopf je Block: 50 + 34 = 84 Byte (avr-size zählt das nicht).
  // Achtung: buffer_create() prüft malloc nicht, die NULL-Prüfung hier greift zu spät.
  ntc_history = buffer_create(NTC_WINDOW);
  ldr_history = buffer_create(LDR_WINDOW);
  if (ntc_history == NULL || ldr_history == NULL) check(STATUS_ERR_STATE);

  int16_t  top = 0, bottom = 0;     // letzter Höchstwert (Lüfter aus) / Tiefstwert (an)
  bool     have_top = false, have_bottom = false;
  int16_t  extreme = 0;                 // Extremwert der laufenden Phase
  uint16_t phase_loops = 0, since_extreme = 0;
  fan_set(false);

  while (1){
    const reading_t r = read_ntc();

    if (!r.ok){
      // Sensorfehler: sicherheitshalber volle Kühlung, Zyklus beginnt neu
      fan_set(true);
      phase_loops = 0;
      show_zone(zone = ZONE_RED);
      finish_loop("", &r);
      continue;
    }

    // Aus: auf neuen Höchstwert warten, an: auf neuen Tiefstwert
    if (phase_loops == 0 || (fan_on ? r.t_dc < extreme : r.t_dc > extreme)){
      extreme = r.t_dc;
      since_extreme = 0;
    } else {
      since_extreme++;
    }
    phase_loops++;

    if (phase_loops >= PHASE_MIN &&
        (since_extreme >= PHASE_STABLE || phase_loops >= PHASE_MAX)){
      if (fan_on){ bottom = extreme; have_bottom = true; }
      else       { top    = extreme; have_top    = true; }
      fan_set(!fan_on);
      phase_loops = 0;
    }

    const char *label = "";
    if (have_top && have_bottom){
      zone = zone_of(r.t_dc, bottom, top);
      show_zone(zone);
    } else {
      zone = ZONE_NONE;
      show_calibrating(phase_loops);
      label = have_top ? "Test " : "Ruhe ";
    }
    finish_loop(label, &r);
  }
}
