/**
 * @file   uart_internal.h
 * @brief  Frame-size specific workers behind uart_transmit()/uart_receive().
 *
 * Only for uart.c. Applications use uart.h, where UART_FRAMESIZE selects
 * the matching pair.
 */
#ifndef UART_INTERNAL_H
#define UART_INTERNAL_H

#include <stdint.h>
#include "uart.h"

/** @brief  Sends a 5..8-bit frame (upper bits ignored). See uart_transmit(). */
status_t      uart_transmit8(uint8_t data);
/** @brief  Sends a 9-bit frame, bit 8 via TXB80. See uart_transmit(). */
status_t      uart_transmit9(uint16_t data);
/** @brief  Receives a 5..8-bit frame. See uart_receive(). */
uart_result_t uart_receive8(uint8_t *data);
/** @brief  Receives a 9-bit frame, bit 8 from RXB80. See uart_receive(). */
uart_result_t uart_receive9(uint16_t *data);

#endif
