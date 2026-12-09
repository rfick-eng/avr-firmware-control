/**
 * @file   adc.h
 * @brief  10-bit ADC: blocking reads (ADC_poll) or interrupt-driven conversions.
 *
 * Fixed configuration from ADC_init(): reference AVcc (5 V on the Uno),
 * ADC clock F_CPU/128 = 125 kHz at 16 MHz, right-adjusted result 0..1023.
 * Result in volts: U = value * 5.0 V / 1024.
 */
#ifndef ADC_H
#define ADC_H

#include <stdint.h>
#include "status.h"

/** ADC input channel (MUX3:0). Arduino Uno: ADC0..ADC5 = A0..A5. */
typedef enum Channel{
  ADC0 = 0b0000,
  ADC1 = 0b0001,
  ADC2 = 0b0010,
  ADC3 = 0b0011,
  ADC4 = 0b0100,
  ADC5 = 0b0101,
  ADC6 = 0b0110,      ///< not routed on the DIP Uno
  ADC7 = 0b0111,      ///< not routed on the DIP Uno
  ADC8 = 0b1000,      ///< internal temperature sensor (needs 1.1 V reference)
  ONEV = 0b1110,      ///< internal 1.1 V bandgap
  GND  = 0b1111       ///< 0 V, for offset checks
}adc_channel_t;

/**
 * @brief  Enables the ADC with AVcc reference and clock F_CPU/128.
 *
 * Bits are only set (|=), never cleared: other ADMUX/ADCSRA bits set before
 * stay as they are. The first conversion after enabling takes 25 ADC clocks.
 *
 * @note  Side effects: writes ADMUX (REFS0) and ADCSRA (ADPS2:0, ADEN).
 */
void ADC_init(void);

/**
 * @brief  Selects the input for the next conversion.
 *
 * @param channel  One of adc_channel_t; not validated.
 * @note  Takes effect at the next conversion start. Not ISR-safe (two writes
 *        to ADMUX).
 */
void ADC_select_channel(adc_channel_t channel);

/**
 * @brief  Converts one channel and waits for the result (blocking).
 *
 * @param channel      Input to convert.
 * @param[out] result  0..1023; must not be NULL (not checked).
 *
 * @retval STATUS_OK           result written.
 * @retval STATUS_ERR_TIMEOUT  Conversion did not finish (ADC not enabled?);
 *                             result unchanged.
 *
 * @note  Blocks about 104 us (13 ADC clocks at 125 kHz).
 * @note  Do not mix with interrupt mode: with ADC_enable_interrupt() active
 *        the ISR also reads the result.
 *
 * @code
 * ADC_init();
 * uint16_t raw;
 * if (ADC_poll(ADC0, &raw) == STATUS_OK) { ... }
 * @endcode
 */
status_t ADC_poll(adc_channel_t channel, uint16_t *result);

/**
 * @brief  Enables the conversion-complete interrupt (ADIE).
 * @warning Also enables global interrupts (sei()) unconditionally.
 */
void ADC_enable_interrupt(void);

/** @brief  Disables the conversion-complete interrupt (ADIE). */
void ADC_disable_interrupt(void);

/**
 * @brief  Sets the function the ADC ISR calls with each result.
 *
 * @param func  Called in interrupt context with the 10-bit result; keep it
 *              short. NULL disables the call (ISR still clears the flag).
 * @note  Set it before ADC_enable_interrupt(): the pointer is written
 *        non-atomically.
 */
void ADC_set_callback(void (func)(uint16_t));

/**
 * @brief  ISR body: reads the result and passes it to the callback.
 * @note   Called by ISR(ADC_vect); not meant to be called directly.
 */
void ADC_handle_Interrupt(void);

/**
 * @brief  Starts one conversion (ADSC) on the selected channel.
 *
 * Use with ADC_enable_interrupt() or poll ADSC/ADIF yourself.
 *
 * @code
 * ADC_set_callback(on_result);
 * ADC_select_channel(ADC1);
 * ADC_enable_interrupt();
 * ADC_start_conversion();   // on_result(value) runs when done
 * @endcode
 */
void ADC_start_conversion(void);

/**
 * @brief  Returns the last conversion result (ADCL first, then ADCH).
 * @return 0..1023. Only valid after a finished conversion.
 */
uint16_t ADC_fetch_conversion(void);
#endif
