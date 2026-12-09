#ifndef TIMER_H
#define TIMER_H

#include "status.h"
#include <stdint.h>
#include <stdbool.h>

/**
 * @file   timer.h
 * @brief  Timer/Counter 0, 1 and 2: modes, frequency, PWM outputs, interrupts.
 *
 * | Timer | Width  | Outputs A / B       | Extras                         |
 * |-------|--------|---------------------|--------------------------------|
 * | 0     | 8 bit  | PD6 (D6) / PD5 (D5) | external clock T0              |
 * | 1     | 16 bit | PB1 (D9) / PB2 (D10)| ICR1 as TOP, input capture, T1 |
 * | 2     | 8 bit  | PB3 (D11) / PD3 (D3)| own prescaler table            |
 *
 * Modes: Normal, CTC, Fast PWM, Phase Correct PWM (all timers),
 * Phase and Frequency Correct PWM (Timer1 only).
 *
 * Typical sequence:
 * @code
 * uint32_t hz;
 * (void)timer_init(HAL_TIMER_1);
 * (void)timer_set_mode(HAL_TIMER_1, TIMER_MODE_FAST_PWM, TIMER_TOP_ICR1);
 * (void)timer_set_frequency(HAL_TIMER_1, 1000, &hz);   // TOP + prescaler
 * (void)timer_set_channel(HAL_TIMER_1, TIMER_CH_A, TIMER_COM_CLEAR);
 * (void)timer_set_duty(HAL_TIMER_1, TIMER_CH_A, 8000); // TOP is 15999 here: 50 %
 * (void)timer_start(HAL_TIMER_1, 0);
 * @endcode
 *
 * All functions are for main context only (not ISR-safe) unless noted.
 * Timer2 always runs synchronously (asynchronous mode: see wip/README.md).
 */

/** Function called from a timer interrupt, see timer_attach_irq(). */
typedef void (*timer_callback_t)(void);

/** Timer instance. */
typedef enum:uint8_t{
  HAL_TIMER_0,
  HAL_TIMER_1,
  HAL_TIMER_2,
  HAL_TIMER_COUNT
} timer_id_t;

/** Compare unit / output pin of a timer. */
typedef enum:uint8_t{
  TIMER_CH_A,
  TIMER_CH_B
} timer_channel_t;

/** Compare output mode (COMnx1:0), see timer_set_channel(). */
typedef enum : uint8_t {
  TIMER_COM_DISCONNECTED,   // 00: Pin normaler GPIO
  TIMER_COM_TOGGLE,         // 01: Toggle on Compare Match
  TIMER_COM_CLEAR,          // 10: Non-inverting PWM / Clear on Match
  TIMER_COM_SET             // 11: Inverting PWM / Set on Match
} timer_com_t;

/** Interrupt source, see timer_attach_irq(). */
typedef enum : uint8_t {
  TIMER_IRQ_OVF,            // TOIEn,  Bit 0
  TIMER_IRQ_COMPA,          // OCIEnA, Bit 1
  TIMER_IRQ_COMPB,          // OCIEnB, Bit 2
  TIMER_IRQ_CAPT,           // ICIE1,  Bit 5 (nur Timer1)
  TIMER_IRQ_COUNT
} timer_irq_t;

/** External clock edge on T0 (PD4) / T1 (PD5). Not usable yet: no API selects it. */
typedef enum : uint8_t {
  TIMER_CLK_EXT_FALLING,    // CS = 110, Pin T0/T1
  TIMER_CLK_EXT_RISING      // CS = 111
} timer_ext_clk_t;

/**
 * Waveform generation mode. Together with timer_top_t it selects one WGM
 * value of the datasheet tables; not every pair exists on every timer.
 */
typedef enum:uint8_t{
    TIMER_MODE_NORMAL,
    TIMER_MODE_CTC,
    TIMER_MODE_FAST_PWM,
    TIMER_MODE_PHASE_CORRECT_PWM,
    TIMER_MODE_PHASE_FREQ_CORRECT_PWM,
    TIMER_MODE_COUNT
} timer_mode_t;

/**
 * Where the counter's TOP comes from. OCRA/ICR1: variable, written by
 * timer_set_frequency(). 0x00FF/0x01FF/0x03FF: fixed (0x1FF/0x3FF Timer1 only).
 * MAX: Normal mode, 0xFF or 0xFFFF.
 */
typedef enum:uint8_t{
  TIMER_TOP_OCRA,
  TIMER_TOP_ICR1,
  TIMER_TOP_0X00FF,
  TIMER_TOP_0X01FF,
  TIMER_TOP_0X03FF,
  TIMER_TOP_MAX,
  TIMER_TOP_COUNT
}timer_top_t;


/**
 * @brief  Claims a timer and resets it to a known, stopped state.
 *
 * Enables the timer's clock in PRR, disables its interrupts, stops the counter
 * (CS bits = 0), selects Normal mode (WGM = 0), disconnects both OC outputs,
 * zeroes TCNT/OCRnA/OCRnB (and ICR1 on Timer1) and clears its pending
 * interrupt flags. Timer2 is forced to synchronous clocking (ASSR = 0).
 * Afterwards the timer belongs to the caller until timer_deinit().
 *
 * @param t  Timer to claim: HAL_TIMER_0, HAL_TIMER_1 or HAL_TIMER_2.
 *
 * @retval STATUS_OK        Timer claimed and reset.
 * @retval STATUS_ERR_PARAM t is not a valid timer id.
 * @retval STATUS_ERR_BUSY  Timer is already claimed (call timer_deinit first).
 *
 * @post  Software state: Normal mode with TOP = 0xFF / 0xFFFF, prescaler
 *        index 0 (clk/1), not suspended. The counter does not run until
 *        timer_start(); without timer_set_frequency() it then runs at clk/1.
 *
 * @note  Side effects: writes PRR, TIMSKn, ASSR (Timer2), TCCRnA/B,
 *        TCCR1C or FOCn bits, TCNTn, OCRnA/B, ICR1 (Timer1), TIFRn. Does not
 *        touch the global interrupt flag or the OC pin direction (DDR).
 * @note  Not reentrant and not ISR-safe: call from main context only and
 *        not while an ISR may use the same timer.
 *
 * @code
 * if (timer_init(HAL_TIMER_1) != STATUS_OK) { handle_error(); }
 * (void)timer_set_mode(HAL_TIMER_1, TIMER_MODE_FAST_PWM, TIMER_TOP_ICR1);
 * @endcode
 */
[[nodiscard]] status_t timer_init(timer_id_t);
/**
 * @brief  Stops a claimed timer, powers it down and releases it.
 *
 * Disables its interrupts, stops the counter, selects Normal mode,
 * disconnects both OC outputs, clears pending interrupt flags and removes
 * all callbacks attached with timer_attach_irq(), then gates the timer clock
 * off in PRR. Works on suspended timers as well.
 *
 * @param t  Timer to release: HAL_TIMER_0, HAL_TIMER_1 or HAL_TIMER_2.
 *
 * @retval STATUS_OK        Timer stopped and released.
 * @retval STATUS_ERR_PARAM t is not a valid timer id.
 * @retval STATUS_ERR_STATE Timer was not claimed by timer_init().
 *
 * @post  Timer is unclaimed and unpowered; timer_init() may claim it again.
 *        TCNT/OCR/ICR keep their values (timer_init() resets them).
 *
 * @warning OC pins stay outputs (DDR is not restored). With the compare
 *          output disconnected they drive their PORT bit, so a pin left at
 *          PORT = 1 goes high immediately. Drive the pin to its safe level
 *          before calling, e.g. motor enable low.
 *
 * @note  Side effects: writes TIMSKn, TCCRnA/B, TCCR1C or FOCn bits, TIFRn,
 *        PRR and this timer's callback table.
 * @note  Not reentrant and not ISR-safe: call from main context only.
 *
 * @code
 * GPIO_set_pin_low(EN1_PIN);           // safe level first
 * (void)timer_deinit(HAL_TIMER_1);
 * @endcode
 */
[[nodiscard]] status_t timer_deinit(timer_id_t);

/**
 * @brief  Starts (or restarts) the counter.
 *
 * Connects the compare outputs configured with timer_set_channel() (they
 * stay disconnected while the timer is stopped) and writes the clock-select
 * bits. TCNT continues from its current value, so stop/start pauses and
 * resumes the count.
 *
 * @param t          Claimed timer.
 * @param prescaler  Clock divider. 0 = keep the current one (chosen by
 *                   timer_set_frequency() or the last explicit value).
 *                   Timer0/1: 1, 8, 64, 256, 1024.
 *                   Timer2:   1, 8, 32, 64, 128, 256, 1024.
 *                   An explicit value is remembered for later starts with 0.
 *
 * @retval STATUS_OK         Counter running.
 * @retval STATUS_ERR_PARAM  Invalid timer id or prescaler not available on
 *                           this timer (nothing is written).
 * @retval STATUS_ERR_STATE  Timer not claimed or suspended.
 *
 * @warning An explicit prescaler in OCRnA/ICR1 modes does not recompute TOP:
 *          the frequency then differs from what timer_set_frequency() reported.
 *          Use explicit values mainly for fixed-TOP modes (Normal, 0xFF, ...),
 *          where timer_set_frequency() is not available.
 * @note    Right after timer_init() without timer_set_frequency(), 0 means clk/1.
 * @note    Timer0 and Timer1 share one prescaler counter; the first tick
 *          after start may come up to N-1 CPU cycles early.
 * @note    Side effects: writes TCCRnA (COM bits) and TCCRnB (CS bits),
 *          stores the prescaler index. Not ISR-safe.
 *
 * @code
 * // Frequency mode: prescaler chosen by set_frequency
 * uint32_t hz;
 * (void)timer_set_frequency(HAL_TIMER_1, 1000, &hz);
 * (void)timer_start(HAL_TIMER_1, 0);
 *
 * // Fixed TOP: Timer0 overflow every 256 * 1024 / 16 MHz = 16.4 ms
 * (void)timer_start(HAL_TIMER_0, 1024);
 * @endcode
 */
[[nodiscard]] status_t timer_start(timer_id_t ,uint16_t prescaler);
/**
 * @brief  Pauses the counter and puts its compare outputs into idle level.
 *
 * Clears the clock-select bits and disconnects both OC outputs, so the pins
 * drive their PORT level: low, or high for TIMER_COM_SET (inverting), as
 * prepared by timer_set_channel(). Mode, TOP, duty, TCNT, prescaler and
 * interrupt enables are kept; timer_start(t, 0) reconnects the outputs and
 * resumes the count with the same prescaler.
 *
 * @param t  Claimed timer; may be suspended.
 *
 * @retval STATUS_OK         Counter stopped (also when already stopped).
 * @retval STATUS_ERR_PARAM  Invalid timer id.
 * @retval STATUS_ERR_STATE  Timer not claimed.
 *
 * @note    No overflow or compare-match interrupts occur while stopped.
 *          Input capture (Timer1) still works: its edge detector runs on the
 *          system clock, so an edge on ICP1 sets ICF1, copies the frozen
 *          TCNT1 into ICR1 and runs an attached CAPT callback
 *          (datasheet 15.6.1). Not in modes with ICR1 as TOP.
 * @note    On a suspended timer the module clock is switched on briefly to
 *          write the registers; the counter may advance a few CPU cycles.
 *          It stays suspended.
 * @note    Side effects: writes TCCRnA (COM bits), TCCRnB (CS bits), PRR
 *          when suspended. Not ISR-safe.
 *
 * @code
 * (void)timer_stop(HAL_TIMER_1);      // PWM pin goes low immediately
 * (void)timer_start(HAL_TIMER_1, 0);  // PWM continues with the same settings
 * @endcode
 */
[[nodiscard]] status_t timer_stop(timer_id_t);
/**
 * @brief  Freezes the whole timer module and gates its clock off (PRR)
 *         to save power.
 *
 * First disconnects both OC outputs, so the pins drop to their idle level
 * (low, or high for TIMER_COM_SET) instead of staying frozen mid-PWM. Then
 * the module clock is switched off; TCNT, mode, prescaler, compare values
 * and flags are kept and timer_resume() continues exactly where it stopped
 * (datasheet 9.9). While suspended the timer registers cannot be accessed:
 * all timer functions except timer_resume(), timer_stop() and
 * timer_deinit() return STATUS_ERR_STATE.
 *
 * @param t  Claimed timer.
 *
 * @retval STATUS_OK         Suspended (also when already suspended).
 * @retval STATUS_ERR_PARAM  Invalid timer id.
 * @retval STATUS_ERR_STATE  Timer not claimed, or Timer2 runs asynchronously.
 *
 * @note    No timer interrupts occur while suspended, not even input capture.
 * @note    Side effects: writes TCCRnA (COM bits) and PRR. Not ISR-safe.
 *
 * @code
 * (void)timer_suspend(HAL_TIMER_2);   // unused for a while, save power
 * ...
 * (void)timer_resume(HAL_TIMER_2);
 * @endcode
 */
[[nodiscard]] status_t timer_suspend(timer_id_t);

/**
 * @brief  Switches a suspended timer's clock back on and continues.
 *
 * The timer resumes in the exact state it was suspended in. If it was
 * running, the compare outputs configured with timer_set_channel() are
 * reconnected; a stopped timer keeps them disconnected until timer_start().
 *
 * @param t  Claimed timer.
 *
 * @retval STATUS_OK         Resumed (also when not suspended).
 * @retval STATUS_ERR_PARAM  Invalid timer id.
 * @retval STATUS_ERR_STATE  Timer not claimed.
 *
 * @note    Interrupt flags pending at suspend time fire right after resume
 *          if their interrupt is enabled and global interrupts are on.
 * @note    Side effects: writes PRR and TCCRnA (COM bits). Not ISR-safe.
 */
[[nodiscard]] status_t timer_resume(timer_id_t);

/**
 * @brief  Selects what a compare output pin (OCnA/OCnB) does.
 *
 * Pin mapping: Timer0 A=PD6 B=PD5, Timer1 A=PB1 B=PB2, Timer2 A=PB3 B=PD3.
 * For any connected mode the pin is first set to its idle level (high for
 * TIMER_COM_SET, otherwise low) and made an output, so it never glitches.
 * The setting is remembered: it is applied immediately while the timer
 * runs, otherwise by timer_start()/timer_resume(). While stopped the pin
 * stays at the idle level.
 *
 * @param t        Claimed timer.
 * @param channel  TIMER_CH_A or TIMER_CH_B.
 * @param com      Meaning depends on the mode:
 *                 - DISCONNECTED: pin is a normal GPIO (DDR/PORT unchanged)
 *                 - TOGGLE: toggle on compare match. Normal/CTC: both
 *                   channels. PWM: channel A only, and only with TOP = OCRnA
 *                   (Timer1 Fast PWM also TOP = ICR1)
 *                 - CLEAR:  Normal/CTC clear on match; PWM non-inverting
 *                 - SET:    Normal/CTC set on match;   PWM inverting
 *
 * @retval STATUS_OK              Setting stored (and applied if running).
 * @retval STATUS_ERR_PARAM       Invalid timer, channel or com; TOGGLE on
 *                                channel B in a PWM mode.
 * @retval STATUS_ERR_UNSUPPORTED TOGGLE on channel A in a PWM mode whose TOP
 *                                is not OCRnA (the pin would stay silent).
 * @retval STATUS_ERR_STATE       Timer not claimed or suspended.
 *
 * @note    Set the mode first. timer_set_mode() later refuses a mode in which
 *          a stored setting would be invalid.
 * @note    Side effects: writes PORTx/DDRx of the OC pin, TCCRnA (COM bits)
 *          while running. Not ISR-safe.
 *
 * @code
 * (void)timer_set_mode(HAL_TIMER_1, TIMER_MODE_FAST_PWM, TIMER_TOP_ICR1);
 * (void)timer_set_channel(HAL_TIMER_1, TIMER_CH_A, TIMER_COM_CLEAR); // D9 PWM
 * @endcode
 */
[[nodiscard]] status_t timer_set_channel(timer_id_t, timer_channel_t,timer_com_t);
/**
 * @brief  Selects the waveform generation mode (WGM bits).
 *
 * @p mode and @p top together pick one WGM value from the datasheet tables,
 * e.g. (FAST_PWM, ICR1) = Timer1 mode 14. Fixed-TOP modes know their TOP at
 * once; for OCRA/ICR1 modes call timer_set_frequency() next, until then
 * timer_set_duty() returns STATUS_ERR_STATE.
 *
 * @param t     Claimed timer.
 * @param mode  Waveform mode.
 * @param top   TOP source; ICR1, 0x01FF, 0x03FF and PHASE_FREQ_CORRECT exist
 *              on Timer1 only.
 *
 * @retval STATUS_OK               Mode written.
 * @retval STATUS_ERR_PARAM        Invalid timer, mode or top value.
 * @retval STATUS_ERR_STATE        Timer not claimed/suspended, or a channel set
 *                                 with timer_set_channel() would be invalid in
 *                                 the new mode (disconnect it first).
 * @retval STATUS_ERR_UNSUPPORTED  This mode/top pair does not exist on @p t.
 *
 * @note   Written immediately, also while running; stop the timer first to
 *         avoid one broken period. Prescaler, OCR and TCNT are kept.
 * @note   Side effects: writes WGM bits in TCCRnA/TCCRnB.
 *
 * @code
 * (void)timer_set_mode(HAL_TIMER_0, TIMER_MODE_FAST_PWM, TIMER_TOP_0X00FF);
 * @endcode
 */
[[nodiscard]] status_t timer_set_mode(timer_id_t,timer_mode_t,timer_top_t);

/**
 * @brief  Sets the period for modes with variable TOP (OCRnA or ICR1).
 *
 * Picks the smallest prescaler whose TOP fits (finest duty resolution),
 * writes TOP and stores the prescaler for timer_start(). Formulas:
 * CTC/Fast PWM f = F_CPU / (N * (TOP + 1)), Phase (+Freq) Correct
 * f = F_CPU / (2 * N * TOP). In CTC mode f is the compare-match rate; a
 * toggling output pin runs at f / 2.
 *
 * @param t               Claimed timer in an OCRA or ICR1 mode.
 * @param hz              Wanted frequency in Hz, > 0. Range at 16 MHz, Fast PWM:
 *                        Timer1 about 0.24 Hz..8 MHz, Timer0/2 about 61 Hz..8 MHz
 *                        (Phase Correct: half).
 * @param[out] actual_hz  Frequency actually reached (rounded down), must not
 *                        be NULL.
 *
 * @retval STATUS_OK         TOP written, prescaler stored.
 * @retval STATUS_ERR_PARAM  hz = 0, actual_hz NULL, or no prescaler fits.
 * @retval STATUS_ERR_STATE  Not claimed/suspended, or the mode has a fixed
 *                           TOP (use timer_start() with a prescaler there).
 *
 * @warning The prescaler only reaches the hardware at the next
 *          timer_start(); called on a running timer the frequency is wrong
 *          until then if the prescaler changed (see docs/to-fix).
 * @warning OCR values are not rescaled: after a new TOP the same duty value
 *          is a different percentage.
 * @note    In Fast PWM with TOP = ICR1, ICR1 is not double-buffered: a new
 *          TOP below the current count makes the counter run to 0xFFFF once
 *          (datasheet 15.9.3). Mode 15 (TOP = OCR1A) avoids that.
 * @note    The chosen TOP is not returned (no timer_get_top() yet).
 *
 * @code
 * uint32_t hz;
 * (void)timer_set_frequency(HAL_TIMER_1, 25000, &hz);   // 25 kHz fan PWM
 * @endcode
 */
[[nodiscard]] status_t timer_set_frequency(timer_id_t, uint32_t hz,uint32_t *actual_hz);

/**
 * @brief  Writes the compare value (OCRnA/OCRnB) of a channel.
 *
 * In PWM modes this is the duty: non-inverting Fast PWM is high for
 * value + 1 of TOP + 1 ticks (value = TOP: always high; value = 0 still
 * gives a 1-tick spike, disconnect the channel for real off). Phase Correct
 * is high for value / TOP (0 = off). In Normal/CTC it is the match point.
 *
 * @param t      Claimed timer with known TOP.
 * @param ch     TIMER_CH_A or TIMER_CH_B.
 * @param value  0..TOP.
 *
 * @retval STATUS_OK         Written. PWM modes apply it at the next TOP or
 *                           BOTTOM (double-buffered), Normal/CTC at once.
 * @retval STATUS_ERR_PARAM  Invalid timer/channel, or value > TOP.
 * @retval STATUS_ERR_STATE  Not claimed/suspended, or TOP still unknown
 *                           (call timer_set_frequency() first).
 *
 * @warning In modes with TOP = OCRnA, channel A IS the TOP register: writing
 *          it changes the frequency (not checked, see docs/to-fix). Use
 *          channel B for PWM there.
 * @note    16-bit writes are atomic. Side effects: writes OCRnA/OCRnB.
 *
 * @code
 * // TOP 15999 (1 kHz at clk/1): 25 % duty
 * (void)timer_set_duty(HAL_TIMER_1, TIMER_CH_A, 3999);
 * @endcode
 */
[[nodiscard]] status_t timer_set_duty(timer_id_t, timer_channel_t , uint16_t value);

/**
 * @brief  Runs @p callback from the timer's interrupt and enables that interrupt.
 *
 * Every timer has its own callback per source: overflow, compare match A/B
 * and (Timer1 only) input capture. Attaching to an already enabled source
 * replaces the callback and keeps a pending event; attaching to a disabled
 * source first clears its stale flag so it does not fire immediately.
 *
 * @param t         Claimed timer.
 * @param irq       TIMER_IRQ_OVF, TIMER_IRQ_COMPA, TIMER_IRQ_COMPB or
 *                  TIMER_IRQ_CAPT (Timer1 only).
 * @param callback  Function called in interrupt context; must not be NULL.
 *
 * @retval STATUS_OK          Callback set and interrupt enabled.
 * @retval STATUS_ERR_PARAM   Invalid timer id, irq or NULL callback.
 * @retval STATUS_ERR_STATE   Timer not claimed or suspended.
 * @retval STATUS_ERR_UNSUPPORTED TIMER_IRQ_CAPT on Timer0/Timer2.
 *
 * @pre    Global interrupts must be enabled (sei()) for the callback to run;
 *         this function does not change the I flag.
 * @note   The callback runs inside the ISR with interrupts disabled: keep it
 *         short, and share data with main code only through volatile
 *         variables (multi-byte values read atomically, e.g. ATOMIC_BLOCK).
 * @note   Safe to call from main context while interrupts are enabled.
 *
 * @code
 * static volatile uint16_t ticks;
 * static void on_overflow(void) { ticks++; }
 *
 * (void)timer_attach_irq(HAL_TIMER_0, TIMER_IRQ_OVF, on_overflow);
 * sei();
 * @endcode
 */
[[nodiscard]] status_t timer_attach_irq(timer_id_t, timer_irq_t, timer_callback_t callback);

/**
 * @brief  Disables a timer interrupt source and removes its callback.
 *
 * A flag that is already pending stays set but no longer triggers the ISR.
 *
 * @param t    Claimed timer.
 * @param irq  Interrupt source, see timer_attach_irq().
 *
 * @retval STATUS_OK, STATUS_ERR_PARAM, STATUS_ERR_STATE, STATUS_ERR_UNSUPPORTED
 *         as for timer_attach_irq().
 *
 * @note   Safe to call from main context while interrupts are enabled.
 *         timer_deinit() detaches all sources of the timer.
 */
[[nodiscard]] status_t timer_detach_irq(timer_id_t, timer_irq_t);
#endif