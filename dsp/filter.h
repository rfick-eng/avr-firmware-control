/**
 * @file   filter.h
 * @brief  Simple filters over the newest values of a ring buffer (buffer.h).
 */
#ifndef FILTER_H_
#define FILTER_H_
#include "buffer.h"

/**
 * @brief  Mean of the newest @p num_taps values.
 *
 * Smooths noise (e.g. ADC readings disturbed by the motor) at the cost of a
 * delay of about num_taps / 2 samples.
 *
 * @param buffer    Source buffer.
 * @param num_taps  Number of values to average: 1..buffer_getlen(buffer).
 *                  0 divides by zero; more than stored values averages
 *                  INVALID_VAL in (neither is checked, see docs/to-fix).
 * @return Integer mean, rounded down.
 */
uint16_t filter_moving_average(buffer_t buffer, uint16_t num_taps);
#endif /* FILTER_H_ */
