/**
 * @file   board_config.h
 * @brief  Board support: settings that depend on this board, not on the chip.
 *
 * Holds one read-only configuration (config_t) that modules read through
 * get_config(). F_CPU comes from the Makefile (-DF_CPU), not from here.
 */
#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#include <stdint.h>
#include <avr/io.h>
#include "uart.h"
// F_CPU kommt über -DF_CPU aus dem Makefile, nicht nochmal hier definieren
// Default Baudrate is conservative Indusrty Standard
// slow enough for bad cables and fast enough for this usecase
#define BAUDRATE 9600UL  /*UL because if normal int on Arduino it will use 16 bit arithmetic
                         causing integer overflow*/
/** USART0 clock pin for synchronous/MSPIM mode (PD4 = Arduino D4). Chip-fixed. */
#define XCK PD4

/** All board settings. */
typedef struct {
    uart_config_t uart;   ///< serial port setup for uart_init()
} config_t;

/**
 * @brief  Returns the board configuration (stored in flash/RAM, read-only).
 *
 * The object is const so modules cannot change it for each other; copy a
 * member if a function needs a non-const pointer.
 *
 * @code
 * uart_config_t uart = get_config()->uart;
 * uart_init(&uart);
 * @endcode
 */
const config_t * get_config(void);
#endif // BOARD_CONFIG_H
