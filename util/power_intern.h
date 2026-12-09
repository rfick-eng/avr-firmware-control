/**
 * @file   power_intern.h
 * @brief  Module clock gating via PRR. Only for HAL drivers, never include from app/.
 *
 * A module with its PRR bit set is frozen and its registers cannot be
 * accessed (datasheet 9.9). Both helpers run atomically, so they are safe
 * against ISRs that change other PRR bits.
 */
#ifndef POWER_INTERN_H
#define POWER_INTERN_H

#include <avr/io.h>
#include <util/atomic.h>

/** @brief  Switches the module clock on (clears @p prr_mask bits in PRR). */
static inline void power_enable(uint8_t prr_mask) {
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { PRR &= (uint8_t)~prr_mask; }
}

/** @brief  Switches the module clock off (sets @p prr_mask bits in PRR). */
static inline void power_disable(uint8_t prr_mask) {
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { PRR |= prr_mask; }
}

#endif
