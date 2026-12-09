/**
 * @file   status.h
 * @brief  Common return codes of all HAL functions.
 *
 * Every HAL function that can fail returns status_t; STATUS_OK is 0, so
 * `if (s != STATUS_OK)` and `if (s)` are equivalent.
 */
#ifndef STATUS_H_
#define STATUS_H_

#include <stdint.h>

typedef enum:uint8_t{
  STATUS_OK = 0,           ///< success
  STATUS_ERR_TIMEOUT,      ///< hardware did not respond in time
  STATUS_ERR_STATE,        ///< call not allowed now (not initialised, busy mode, suspended, ...)
  STATUS_ERR_PARAM,        ///< invalid argument
  STATUS_ERR_CHECKSUM,     ///< data corrupted (currently unused)
  STATUS_ERR_BUSY,         ///< resource already in use (e.g. timer claimed)
  STATUS_ERR_UNSUPPORTED   ///< valid request the hardware/mode cannot do
}status_t;

#endif /* STATUS_H_ */
