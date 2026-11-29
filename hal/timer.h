#ifndef TIMER_H
#define TIMER_H

#include "status.h"
#include <stdint.h>
#include <stdbool.h>

// Clock Sources

// timer0 modes : normal , ctc , fast pwm, phase correct pwm

/*timer1 modes:
- normal
- Clear Timer on Compare Match (CTC) Mode
- Fast PWM Mode
- Phase Correct PWM Mode
-  Phase and Frequency Correct PWM Mode
*/  
// timer1 features Input Capture and Noice Canceler

// timer2 feature async clocking
/*
timer 2 modes:
- normal
- ctc
- fast pwm
- phase correct pwm
*/

typedef void (*timer_callback_t)(void);

typedef enum:uint8_t{ 
  HAL_TIMER_0, 
  HAL_TIMER_1, 
  HAL_TIMER_2,
  HAL_TIMER_COUNT
} timer_id_t;

typedef enum:uint8_t{ 
  TIMER_CH_A,
  TIMER_CH_B
} timer_channel_t;

typedef enum : uint8_t {
  TIMER_COM_DISCONNECTED,   // 00: Pin normaler GPIO
  TIMER_COM_TOGGLE,         // 01: Toggle on Compare Match
  TIMER_COM_CLEAR,          // 10: Non-inverting PWM / Clear on Match
  TIMER_COM_SET             // 11: Inverting PWM / Set on Match
} timer_com_t;

typedef enum : uint8_t {
  TIMER_IRQ_OVF,            // TOIEn,  Bit 0
  TIMER_IRQ_COMPA,          // OCIEnA, Bit 1
  TIMER_IRQ_COMPB,          // OCIEnB, Bit 2
  TIMER_IRQ_CAPT,           // ICIE1,  Bit 5 (nur Timer1)
  TIMER_IRQ_COUNT
} timer_irq_t;

typedef enum : uint8_t {
  TIMER_CLK_EXT_FALLING,    // CS = 110, Pin T0/T1
  TIMER_CLK_EXT_RISING      // CS = 111
} timer_ext_clk_t;

typedef enum:uint8_t{
    TIMER_MODE_NORMAL,
    TIMER_MODE_CTC,
    TIMER_MODE_FAST_PWM,
    TIMER_MODE_PHASE_CORRECT_PWM,
    TIMER_MODE_PHASE_FREQ_CORRECT_PWM,
    TIMER_MODE_COUNT
} timer_mode_t;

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
[[nodiscard]] status_t timer_set_mode(timer_id_t,timer_mode_t,timer_top_t);
[[nodiscard]] status_t timer_set_frequency(timer_id_t, uint32_t hz,uint32_t *actual_hz);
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