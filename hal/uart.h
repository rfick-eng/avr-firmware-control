/**
 * @file   uart.h
 * @brief  USART0 (Arduino D0 = RX, D1 = TX, also the USB serial port).
 *
 * Blocking transmit/receive with a loop-count timeout. The frame size for
 * uart_transmit()/uart_receive() is fixed at build time by UART_FRAMESIZE
 * (Makefile, default 8); 9 switches both to uint16_t data.
 *
 * Known problems are listed in docs/to-fix (baud rounding, reinit, MSPIM).
 */
#ifndef UART_H
#define UART_H

#include <stdint.h>
#include "status.h"

#ifndef UART_FRAMESIZE
  #error "UART_FRAMESIZE must be defined by Build-System"
#endif

/** Operating mode (UMSEL01:0). */
typedef enum {
    UART_MODE_ASYNC,    ///< normal UART
    UART_MODE_SYNC,     ///< synchronous, clock on XCK (PD4)
    UART_MODE_MSPIM     ///< SPI master; work in progress, not functional
} uart_mode_t;

/** Data bits per frame (UCSZ02:0). Must match UART_FRAMESIZE. */
typedef enum{
  UART_FRAME_SIZE_5 = 0b000,
  UART_FRAME_SIZE_6 = 0b001,
  UART_FRAME_SIZE_7 = 0b010,
  UART_FRAME_SIZE_8 = 0b011,  // UCSZ01=1, UCSZ00=1
  UART_FRAME_SIZE_9 = 0b111
}framesize_t;

/** Parity (UPM01:0). */
typedef enum{
  UART_PARITY_DISABLED = 0b00,
  UART_PARITY_EVEN     = 0b10,
  UART_PARITY_ODD      = 0b11
}parity_t;


/** Clock polarity/phase for MSPIM (currently unused, see uart_mode_t). */
typedef enum{
  SPI_MODE_0 = 0b00,  // UCPHA=0, UCPOL=0
  SPI_MODE_1 = 0b01,  // UCPHA=1, UCPOL=0
  SPI_MODE_2 = 0b10,  // UCPHA=0, UCPOL=1
  SPI_MODE_3 = 0b11   // UCPHA=1, UCPOL=1
}spi_mode_t;

/** Complete UART setup, usually taken from get_config()->uart (bsp). */
typedef struct {
    uint32_t    baudrate;            ///< bit/s; 0 = BAUDRATE from board_config.h
    uart_mode_t mode;
    framesize_t framesize;
    parity_t    parity;
    uint8_t     two_stop_bits;       ///< 0 = 1 stop bit, 1 = 2 stop bits
    uint8_t     async_double_speed;  ///< 1 = U2X0 (async only), halves the divider
    spi_mode_t  spi_mode;            ///< MSPIM only, currently ignored

} uart_config_t;

// Raw link-layer error bits observed on a received byte (from UCSR0A).
// More than one can be set at once, so they're independent flags, not an
// exclusive status_t code -- the caller decides which one(s) matter to them.
#define UART_ERR_OVERRUN (1 << 0)
#define UART_ERR_FRAME   (1 << 1)
#define UART_ERR_PARITY  (1 << 2)

/** Result of uart_receive(): transport status plus line errors of the byte. */
typedef struct {
    status_t status;      // transport result: STATUS_OK or STATUS_ERR_TIMEOUT
    uint8_t  link_errors;  // bitmask of UART_ERR_* flags for the byte received (0 if none)
} uart_result_t;

/**
 * @brief  Configures USART0 and enables receiver and transmitter.
 *
 * Runs with interrupts disabled and restores SREG afterwards.
 *
 * @param config  Settings; must not be NULL (not checked). Not modified,
 *                but the parameter is non-const: copy a const config first.
 *
 * @note  No return value: invalid modes or baud rates are not reported.
 * @note  Side effects: writes UCSR0A/B/C, UBRR0; MSPIM also DDRD (XCK).
 *
 * @code
 * uart_config_t cfg = get_config()->uart;
 * uart_init(&cfg);
 * (void)uart_print("hello\r\n");
 * @endcode
 */
void     uart_init(uart_config_t *config);

/**
 * @brief  Waits for a running transmission, discards pending RX data and
 *         configures USART0 again.
 *
 * @retval STATUS_OK           Reconfigured.
 * @retval STATUS_ERR_PARAM    uart_init() was never called.
 * @retval STATUS_ERR_TIMEOUT  Transmit did not complete (also right after
 *                             uart_init() without any transmit, see to-fix).
 */
status_t uart_reinit(uart_config_t *config);

#if UART_FRAMESIZE == 9
  /**
   * @brief  Sends one 9-bit frame (bit 8 via TXB80). Blocks until the
   *         transmit buffer is free, not until the frame is on the wire.
   * @retval STATUS_OK, STATUS_ERR_TIMEOUT (buffer never became free)
   */
  status_t      uart_transmit(uint16_t data);
  /**
   * @brief  Waits for one 9-bit frame.
   * @param[out] data  Received value; written only on STATUS_OK.
   * @return status STATUS_OK or STATUS_ERR_TIMEOUT, link_errors UART_ERR_* bits.
   */
  uart_result_t uart_receive(uint16_t *data);
#else
  /**
   * @brief  Sends one byte. Blocks until the transmit buffer is free, not
   *         until the byte is on the wire.
   * @retval STATUS_OK, STATUS_ERR_TIMEOUT (buffer never became free)
   */
  status_t      uart_transmit(uint8_t data);
  /**
   * @brief  Waits for one byte.
   * @param[out] data  Received byte; written only on STATUS_OK.
   * @return status STATUS_OK or STATUS_ERR_TIMEOUT (no byte within the
   *         timeout, normal when nothing is sent), link_errors UART_ERR_* bits.
   *
   * @code
   * uint8_t c;
   * uart_result_t r = uart_receive(&c);
   * if (r.status == STATUS_OK && r.link_errors == 0) { ... }
   * @endcode
   */
  uart_result_t uart_receive(uint8_t *data);
#endif

/** @brief  Reads and discards all bytes waiting in the receive buffer. */
void     uart_flush(void);

/** @brief  Returns 1 if a received byte is waiting (RXC0), else 0. Does not block. */
uint8_t  uart_data_available(void);

/**
 * @brief  Sends a 0-terminated string with uart_transmit().
 * @param str  Must not be NULL (not checked).
 * @retval STATUS_OK, or the first error of uart_transmit() (rest not sent).
 */
status_t uart_print(const char *str);

#endif
