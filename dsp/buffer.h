/**
 * @file   buffer.h
 * @brief  Ring buffer (FIFO) of uint16_t samples on the heap.
 *
 * When full, buffer_insert() overwrites the oldest value and counts an
 * overflow, so the buffer always holds the newest buffer_size samples.
 * Typical use: last N ADC readings for filter.h.
 *
 * @warning Not interrupt-safe: inserting in an ISR while main code pops or
 *          peeks needs ATOMIC_BLOCK around the main-code calls.
 * @note    Uses malloc: 12 bytes + 2 * size bytes of the 2 KB RAM.
 */
#ifndef BUFFER_H_
#define BUFFER_H_

#include <inttypes.h>

/** Returned by buffer_pop()/buffer_peek() when no value is available.
 *  Note: 0xFF is also a valid sample (see docs/to-fix). */
#define INVALID_VAL 0xFF

// ADT pattern
typedef struct buffer buffer;   // buffer instance representation (opaque record)
typedef buffer* buffer_t;       // handle to buffer instance (opaque pointer)
typedef uint16_t item_t;        // value type stored in buffer instance

/**
 * @brief  Allocates an empty buffer for @p buffer_size values.
 * @param buffer_size  Capacity, must be > 0 (not checked).
 * @return Handle. Allocation failure is not detected (see docs/to-fix).
 *
 * @code
 * buffer_t samples = buffer_create(8);
 * buffer_insert(samples, adc_value);
 * uint16_t avg = filter_moving_average(samples, buffer_getlen(samples));
 * buffer_delete(&samples);   // samples is NULL afterwards
 * @endcode
 */
buffer_t buffer_create(uint16_t buffer_size);   // constructor

/** @brief  Frees the buffer and sets *buffer to NULL. NULL is ignored. */
void buffer_delete(buffer_t* buffer);           // destructor

// FIFO logic

/** @brief  Appends @p value; when full, the oldest value is dropped and counted. */
void buffer_insert(buffer_t buffer, item_t value);  // insert new value

/** @brief  Removes and returns the oldest value; INVALID_VAL if empty. */
item_t buffer_pop(buffer_t buffer);                 // return oldest value and consume it

/**
 * @brief  Returns a value without removing it.
 * @param age  0 = newest, buffer_getlen() - 1 = oldest.
 * @return The value, or INVALID_VAL if age >= buffer_getlen().
 */
item_t buffer_peek(buffer_t buffer, uint16_t age);  // return value with age and do not consume it

/** @brief  Number of values currently stored (0..buffer_size). */
uint16_t buffer_getlen(buffer_t buffer);                // number of valid inserted values

/** @brief  Number of values overwritten because the buffer was full. */
uint32_t buffer_get_overflow_count(buffer_t buffer);    // number of overflows since creation

#endif /* BUFFER_H_ */
