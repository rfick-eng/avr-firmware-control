/**
 * @file   gpio.h
 * @brief  Digital I/O for the ATmega328P ports B, C and D.
 *
 * Pins are addressed as {port, pin}, e.g. Arduino D9 = {GPIO_PORT_B, GPIO_PIN_Px1}.
 * All functions are plain read-modify-write accesses to DDRx/PORTx/PINx.
 *
 * @warning Not interrupt-safe: the pin number is a runtime value, so each write
 *          compiles to load/modify/store, not to an atomic sbi/cbi. If an ISR
 *          (e.g. a timer callback) writes the same port while main code does,
 *          one of the updates can be lost. Wrap main-code writes to shared
 *          ports in ATOMIC_BLOCK.
 */
#ifndef GPIO_H_
#define GPIO_H_

#include <stdint.h>
#include "status.h"

/** Pin level as returned by GPIO_read_pin(). */
#define GPIO_HIGH 0x1
#define GPIO_LOW 0x0

/** Bit number within a port (Px0..Px7). */
typedef enum GPIO_pin : uint8_t{
    GPIO_PIN_Px0 = 0,
    GPIO_PIN_Px1 = 1,
    GPIO_PIN_Px2 = 2,
    GPIO_PIN_Px3 = 3,
    GPIO_PIN_Px4 = 4,
    GPIO_PIN_Px5 = 5,
    GPIO_PIN_Px6 = 6,
    GPIO_PIN_Px7 = 7
} gpio_pin_t;

/** I/O port. Arduino Uno: B = D8..D13, C = A0..A5, D = D0..D7. */
typedef enum GPIO_port : uint8_t{
    GPIO_PORT_B = 0,
    GPIO_PORT_C = 1,
    GPIO_PORT_D = 2
} gpio_port_t;

/** One physical pin. */
typedef struct GPIOid{
  gpio_port_t port;
  gpio_pin_t  pin;
}gpio_id_t;

// configuration

/**
 * @brief  Makes the pin an input (DDR bit = 0).
 *
 * The PORT bit is not changed: if it was 1 the pull-up stays enabled.
 *
 * @retval STATUS_OK         Done.
 * @retval STATUS_ERR_PARAM  Unknown port.
 */
status_t GPIO_set_input(gpio_id_t);

/**
 * @brief  Makes the pin an output (DDR bit = 1).
 *
 * The pin immediately drives its current PORT bit. Set the level with
 * GPIO_set_pin_low()/GPIO_set_pin_high() first to avoid a glitch.
 *
 * @retval STATUS_OK         Done.
 * @retval STATUS_ERR_PARAM  Unknown port.
 *
 * @code
 * const gpio_id_t led = { GPIO_PORT_D, GPIO_PIN_Px2 };   // D2
 * (void)GPIO_set_pin_low(led);
 * (void)GPIO_set_output(led);
 * @endcode
 */
status_t GPIO_set_output(gpio_id_t);

/**
 * @brief  Makes the pin an input with the internal pull-up (about 20-50 kOhm).
 *
 * Typical for buttons wired to GND: released reads GPIO_HIGH, pressed GPIO_LOW.
 *
 * @retval STATUS_OK         Done.
 * @retval STATUS_ERR_PARAM  Unknown port.
 */
status_t GPIO_set_pullup(gpio_id_t);

// writing pins

/**
 * @brief  Sets the PORT bit: output drives high, input enables the pull-up.
 * @retval STATUS_OK, STATUS_ERR_PARAM (unknown port)
 */
status_t GPIO_set_pin_high(gpio_id_t);

/**
 * @brief  Clears the PORT bit: output drives low, input has no pull-up.
 * @retval STATUS_OK, STATUS_ERR_PARAM (unknown port)
 */
status_t GPIO_set_pin_low(gpio_id_t);

/**
 * @brief  Inverts the PORT bit (output level, or pull-up on an input).
 * @retval STATUS_OK, STATUS_ERR_PARAM (unknown port)
 */
status_t GPIO_toggle_pin(gpio_id_t);

// reading pins

/**
 * @brief  Reads the actual pin level (PINx), for inputs and outputs.
 *
 * @param[out] value  GPIO_HIGH or GPIO_LOW; must not be NULL (not checked).
 *
 * @retval STATUS_OK         value written.
 * @retval STATUS_ERR_PARAM  Unknown port; value unchanged.
 *
 * @note   A level change is visible in PINx after about one CPU cycle
 *         (synchronizer); read it in a separate step after writing.
 */
status_t GPIO_read_pin(gpio_id_t, uint8_t *value);

#endif /* GPIO_H_ */
