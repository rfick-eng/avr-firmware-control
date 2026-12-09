// Automatischer Kühler: Thermistor steuert den Lüfter (L293D, Kanal 1),
// LEDs zeigen die Wärmestufe, die weiße LED leuchtet bei Dunkelheit.
// Sensorwerte werden über einen Ringpuffer (buffer.h) und einen gleitenden
// Mittelwert (filter.h) geglättet, die Temperatur geht per UART raus.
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
// Die Stufen schalten nach Temperatur in 0,1 °C (ntc_to_decicelsius).
#define STAGE_COUNT     3
static const int16_t stage_on[STAGE_COUNT] = { 250, 270, 290 };  // 25 / 27 / 29 °C
#define TEMP_HYST       5     // 0,5 °C: erst so viel kühler wird zurückgeschaltet
#define HOLD_LOOPS      100   // ca. 10 s kühl genug, bevor zurückgeschaltet wird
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

// LDR nach 5 V, 10 kOhm nach GND: je DUNKLER, desto KLEINER der Wert
#define DARK_ON         400   // abgeglichen: dunkel ca. 300, hell 600-700
#define DARK_OFF        480

// Lüfter-PWM je Stufe (0..255). Stufe 0 und 1 (grün) = aus, ab gelb wird gekühlt
static const uint8_t stage_speed[STAGE_COUNT + 1] = { 0, 0, 210, 255 };
#define KICK_MS         300   // Anlaufschub mit voller Leistung

#define PWM_HZ          1000UL  // L293D ist laut Datenblatt nur bis ca. 5 kHz ausgelegt
#define SPEED_MAX       255
#define SAMPLES         8     // ADC-Messungen pro Durchlauf (gegen PWM-Störungen)
#define NTC_WINDOW      16    // gleitender Mittelwert über 16 Durchläufe = 1,6 s
#define LDR_WINDOW      8     // 0,8 s
#define LOOP_MS         100

//------------------- Ablauf-Schleife -------------------
#define DEMO_LOOP       0     // 1 = fester Ablauf, 0 = Kühler nach Thermistor
#define PHASE_LOOPS     20    // Dauer je Schritt, ca. 2 s

#if DEMO_LOOP
typedef struct {
  uint8_t leds;    // Anzahl leuchtender LEDs (grün, gelb, rot)
  uint8_t speed;   // Lüfter-PWM
} phase_t;

static const phase_t demo[] = {
  { 1,   0 },      // grün
  { 2,   0 },      // gelb
  { 3,   0 },      // rot
  { 3, 255 },      // Lüfter rot
  { 2, 210 },      // Lüfter gelb
  { 1, 200 },      // Lüfter grün
  { 0,   0 },      // Lüfter und LEDs zusammen aus
};
#endif

//------------------- Pins -------------------
static const gpio_id_t EN1_PIN = { GPIO_PORT_B, GPIO_PIN_Px1 }; // D9, OC1A
static const gpio_id_t IN1_PIN = { GPIO_PORT_B, GPIO_PIN_Px0 }; // D8
static const gpio_id_t IN2_PIN = { GPIO_PORT_D, GPIO_PIN_Px7 }; // D7

static const gpio_id_t stage_led[STAGE_COUNT] = {
  // Reihenfolge = Balken: zuerst grün, dann gelb, dann rot
  { GPIO_PORT_D, GPIO_PIN_Px4 },   // D4 grün
  { GPIO_PORT_D, GPIO_PIN_Px3 },   // D3 gelb
  { GPIO_PORT_D, GPIO_PIN_Px2 },   // D2 rot
};
static const gpio_id_t LIGHT_LED = { GPIO_PORT_B, GPIO_PIN_Px5 }; // D13 weiß

#define NTC_CHANNEL     ADC0    // A0
#define LDR_CHANNEL     ADC1    // A1

static uint16_t pwm_top;        // TOP von Timer1, passend zu PWM_HZ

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

//------------------- LEDs -------------------
static void led_write(gpio_id_t led, bool on){
  if (on) GPIO_set_pin_high(led);
  else    GPIO_set_pin_low(led);
}

static void leds_init(void){
  for (uint8_t i = 0; i < STAGE_COUNT; i++) GPIO_set_output(stage_led[i]);
  GPIO_set_output(LIGHT_LED);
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

// Neue Wärmestufe 0..STAGE_COUNT mit Hysterese, t_dc in 0,1 °C
static uint8_t next_stage(uint8_t stage, int16_t t_dc){
  while (stage < STAGE_COUNT && t_dc >= stage_on[stage]) stage++;
  while (stage > 0 && t_dc < stage_on[stage - 1] - TEMP_HYST) stage--;
  return stage;
}

//------------------- Ausgabe zum Einstellen der Schwellen -------------------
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

int main(void){
  check(motor_init());
  leds_init();
  ADC_init();

  uart_config_t uart = get_config()->uart;
  uart_init(&uart);

  // Verläufe für die Glättung. Heap je Puffer: 14 Byte Verwaltung + 2 * Fenster,
  // plus 2 Byte malloc-Kopf je Block: 50 + 34 = 84 Byte (avr-size zählt das nicht).
  // Achtung: buffer_create() prüft malloc nicht, die NULL-Prüfung hier greift zu spät.
  buffer_t ntc_history = buffer_create(NTC_WINDOW);
  buffer_t ldr_history = buffer_create(LDR_WINDOW);
  if (ntc_history == NULL || ldr_history == NULL) check(STATUS_ERR_STATE);

  uint8_t stage = 0;
  bool    dark  = false;
  uint8_t ticks = 0;
  uint8_t cool  = 0;               // Durchläufe, in denen eine kleinere Stufe reicht
#if DEMO_LOOP
  uint8_t phase       = 0;
  uint8_t phase_ticks = 0;
#endif

  while(1){
    uint16_t ntc_raw = 0, ntc = 0;
    uint16_t ldr_raw = 0, ldr = 0;

    // Sensorfehler sofort am Rohwert erkennen, nicht erst nach der Glättung:
    // sicherheitshalber volle Kühlung
    const bool ntc_ok = sensor_read(NTC_CHANNEL, ntc_history, &ntc_raw, &ntc)
                        && ntc_raw >= NTC_MIN && ntc_raw <= NTC_MAX;

    // Temperatur aus dem geglätteten Wert; ohne gültige Temperatur volle Kühlung
    int16_t temp_dc = 0;
    const bool temp_ok = ntc_ok && ntc_to_decicelsius(&NTC_PARAMS, ntc, &temp_dc) == STATUS_OK;
    const uint8_t new_stage = temp_ok ? next_stage(stage, temp_dc) : STAGE_COUNT;

#if DEMO_LOOP
    // Fester Ablauf, der Thermistor wird nur angezeigt
    (void)new_stage;
    (void)cool;
    if (phase_ticks == 0){
      stage = demo[phase].leds;
      check(motor_set(demo[phase].speed));
    }
    if (++phase_ticks >= PHASE_LOOPS){
      phase_ticks = 0;
      phase = (uint8_t)((phase + 1u) % (sizeof demo / sizeof demo[0]));
    }
#else
    if (new_stage >= stage) cool = 0;
    else if (cool < HOLD_LOOPS) cool++;

    // Hochschalten sofort, zurückschalten erst nach der Nachlaufzeit
    if (new_stage > stage || cool >= HOLD_LOOPS){
      const uint8_t speed = stage_speed[new_stage];
      if (stage_speed[stage] == 0 && speed > 0){  // aus dem Stand: kurz voll anschieben
        check(motor_set(SPEED_MAX));
        _delay_ms(KICK_MS);
      }
      check(motor_set(speed));
      stage = new_stage;
      cool  = 0;
    }
#endif
    // Balkenanzeige: Stufe 1 = grün, 2 = grün + gelb, 3 = alle
    for (uint8_t i = 0; i < STAGE_COUNT; i++) led_write(stage_led[i], i < stage);

    if (sensor_read(LDR_CHANNEL, ldr_history, &ldr_raw, &ldr)){
      if (ldr < DARK_ON)       dark = true;
      else if (ldr > DARK_OFF) dark = false;
      led_write(LIGHT_LED, dark);
    }

    if (++ticks >= 5){             // alle ca. 500 ms
      ticks = 0;
      // Format wird von tools/serial_echo.py gelesen: "T=23.4C  NTC=..."
      (void)uart_print("T=");
      if (temp_ok){
        print_temp(temp_dc);
        (void)uart_print("C");
      } else {
        (void)uart_print("--.-C");
      }
      print_value("  NTC=", ntc);
      print_value(" (roh ", ntc_raw);
      print_value(")  LDR=", ldr);
      print_value(" (roh ", ldr_raw);
      (void)uart_print(")");
      print_value("  Stufe=", stage);
      (void)uart_print("\r\n");
    }

    _delay_ms(LOOP_MS);
  }
}
