/**
 * @file   led.h
 * @brief  Single LED on top of gpio.h (active high: pin -> resistor -> LED -> GND).
 *
 * The module stores exactly one pin. For several LEDs use gpio.h directly.
 */
#ifndef LED_H_
#define LED_H_

#include <avr/io.h>
#include "gpio.h"
#include "status.h"

/**
 * @brief  Selects the LED pin and makes it an output.
 *
 * @param id  Pin of the LED; replaces a previously selected pin.
 * @retval STATUS_OK, STATUS_ERR_PARAM (unknown port)
 *
 * @code
 * (void)LED_init((gpio_id_t){ GPIO_PORT_B, GPIO_PIN_Px5 });  // D13, on-board "L"
 * (void)LED_on();
 * @endcode
 */
status_t LED_init(gpio_id_t);

/**
 * @brief  Switches the LED on (pin high).
 * @warning Without LED_init() this drives PB0 (Arduino D8).
 */
status_t LED_on(void);

/** @brief  Switches the LED off (pin low). Same warning as LED_on(). */
status_t LED_off(void);

/** @brief  Inverts the LED. Same warning as LED_on(). */
status_t LED_toggle(void);

#endif /* LED_H_ */
