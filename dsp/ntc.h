/**
 * @file   ntc.h
 * @brief  NTC thermistor: ADC value -> temperature (Beta equation).
 *
 * Expected circuit (ratiometric, ADC reference = AVcc = divider supply):
 *
 *     5 V --- R_series ---+--- NTC --- GND
 *                         |
 *                       ADC pin
 *
 * Warmer -> smaller NTC resistance -> smaller ADC value.
 * Accuracy depends on the part's R and B tolerance; calibrate r_nominal
 * against a reference thermometer (see app/main.c).
 */
#ifndef NTC_H_
#define NTC_H_

#include <stdint.h>
#include "status.h"

/** Thermistor and divider values, from the part's datasheet or calibration. */
typedef struct {
  float r_series;   ///< Ohm, fixed resistor between 5 V and the ADC pin
  float r_nominal;  ///< Ohm, NTC resistance at t_nominal (e.g. 10000)
  float t_nominal;  ///< deg C, reference temperature of r_nominal (usually 25)
  float beta;       ///< K, B value (e.g. 3950)
} ntc_params_t;

/**
 * @brief  Converts a 10-bit ADC reading to tenths of a degree Celsius.
 *
 * R_ntc = r_series * adc / (1024 - adc)
 * 1/T   = 1/T_nominal + ln(R_ntc / r_nominal) / beta     (T in kelvin)
 *
 * @param p           Thermistor parameters, must not be NULL.
 * @param adc         ADC value 1..1022 (averaged values are fine).
 * @param[out] t_dc   Temperature in 0.1 deg C, e.g. 234 = 23.4 deg C.
 *
 * @retval STATUS_OK         t_dc written.
 * @retval STATUS_ERR_PARAM  NULL pointer, adc 0 (NTC shorted) or >= 1023
 *                           (NTC open), or result outside -100..+300 deg C
 *                           (wrong parameters). t_dc unchanged.
 *
 * @note   Uses float and logf: about 1 KB flash, roughly 0.2 ms per call
 *         at 16 MHz. Not ISR-critical, but avoid calling it in an ISR.
 *
 * @code
 * static const ntc_params_t ntc = { 10000.0f, 10000.0f, 25.0f, 3950.0f };
 * int16_t t;
 * if (ntc_to_decicelsius(&ntc, adc_value, &t) == STATUS_OK) { ... }
 * @endcode
 */
status_t ntc_to_decicelsius(const ntc_params_t *p, uint16_t adc, int16_t *t_dc);

#endif /* NTC_H_ */
