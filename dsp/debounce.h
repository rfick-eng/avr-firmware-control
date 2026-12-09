/**
 * @file   debounce.h
 * @brief  Edge detection for a bouncing button (shift-register method).
 */
#ifndef DEBOUNCE_H_
#define DEBOUNCE_H_

#include "../hal/gpio.h"

/**
 * @brief  Samples @p pin once and reports a debounced edge.
 *
 * Call at a fixed rate, e.g. every 1-5 ms. Each call shifts !level into a
 * 16-bit history. GPIO_LOW is returned exactly once, when the pin was LOW
 * and then stayed HIGH for the following 12 samples; otherwise GPIO_HIGH.
 * With a pull-up button (pressed = LOW) this fires on the debounced
 * RELEASE, not on the press (see docs/to-fix).
 *
 * @param pin  Input pin; read with GPIO_read_pin().
 * @return GPIO_LOW once per debounced edge, GPIO_HIGH otherwise.
 *
 * @warning One shared history for all pins: debounce only one pin with it.
 *
 * @code
 * if (debounce(button) == GPIO_LOW) { toggle_mode(); }
 * _delay_ms(2);
 * @endcode
 */
uint8_t debounce(gpio_id_t);

#endif /* DEBOUNCE_H_ */
