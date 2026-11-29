// Automatischer Kühler: Thermistor steuert den Lüfter (L293D, Kanal 1),
// LEDs zeigen die Wärmestufe, die weiße LED leuchtet bei Dunkelheit.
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

//------------------- Einstellungen (ADC-Rohwerte 0..1023) -------------------
// Thermistor nach GND, 10 kOhm nach 5 V: je WÄRMER, desto KLEINER der Wert.
// abgeglichen: Raum ca. 690, mit Fingern bis ca. 617
#define STAGE_COUNT     3
static const uint16_t stage_on[STAGE_COUNT] = { 650, 630, 620 };
#define TEMP_HYST       4     // erst so viel kühler wird zurückgeschaltet
#define HOLD_LOOPS      100   // ca. 10 s kühl genug, bevor zurückgeschaltet wird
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
#define SAMPLES         8
#define LOOP_MS         100

//------------------- Ablauf-Schleife -------------------
#define DEMO_LOOP       1     // 1 = fester Ablauf, 0 = Kühler nach Thermistor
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
  { GPIO_PORT_D, GPIO_PIN_Px2 },   // D2 grün
  { GPIO_PORT_D, GPIO_PIN_Px3 },   // D3 gelb
  { GPIO_PORT_D, GPIO_PIN_Px4 },   // D4 rot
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

// Neue Wärmestufe 0..STAGE_COUNT mit Hysterese
static uint8_t next_stage(uint8_t stage, uint16_t ntc){
  while (stage < STAGE_COUNT && ntc <= stage_on[stage]) stage++;
  while (stage > 0 && ntc > stage_on[stage - 1] + TEMP_HYST) stage--;
  return stage;
}

//------------------- Ausgabe zum Einstellen der Schwellen -------------------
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

  uint8_t stage = 0;
  bool    dark  = false;
  uint8_t ticks = 0;
  uint8_t cool  = 0;               // Durchläufe, in denen eine kleinere Stufe reicht
#if DEMO_LOOP
  uint8_t phase       = 0;
  uint8_t phase_ticks = 0;
#endif

  while(1){
    uint16_t ntc = 0;
    uint16_t ldr = 0;

    // Sensorfehler: sicherheitshalber volle Kühlung
    const bool ntc_ok = adc_average(NTC_CHANNEL, &ntc) == STATUS_OK
                        && ntc >= NTC_MIN && ntc <= NTC_MAX;
    const uint8_t new_stage = ntc_ok ? next_stage(stage, ntc) : STAGE_COUNT;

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

    if (adc_average(LDR_CHANNEL, &ldr) == STATUS_OK){
      if (ldr < DARK_ON)       dark = true;
      else if (ldr > DARK_OFF) dark = false;
      led_write(LIGHT_LED, dark);
    }

    if (++ticks >= 5){             // alle ca. 500 ms
      ticks = 0;
      print_value("NTC=", ntc);
      print_value("  LDR=", ldr);
      print_value("  Stufe=", stage);
      (void)uart_print("\r\n");
    }

    _delay_ms(LOOP_MS);
  }
}
