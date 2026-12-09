#include "ntc.h"
#include <math.h>

#define KELVIN_OFFSET   273.15f
#define ADC_STEPS       1024u      // 10-bit ADC: value = 1024 * Vin / Vref
#define T_MIN_C         (-100.0f)  // plausible range; outside = wrong parameters
#define T_MAX_C         300.0f

status_t ntc_to_decicelsius(const ntc_params_t *p, uint16_t adc, int16_t *t_dc){
  if (p == nullptr || t_dc == nullptr) return STATUS_ERR_PARAM;
  if (adc == 0 || adc >= ADC_STEPS - 1u) return STATUS_ERR_PARAM;   // shorted / open

  // Divider: adc / 1024 = R_ntc / (R_ntc + R_series)
  const float r_ntc = p->r_series * (float)adc / (float)(ADC_STEPS - adc);

  // Beta equation, temperatures in kelvin
  const float inv_t = 1.0f / (p->t_nominal + KELVIN_OFFSET)
                    + logf(r_ntc / p->r_nominal) / p->beta;
  const float t_c = 1.0f / inv_t - KELVIN_OFFSET;

  if (!(t_c >= T_MIN_C && t_c <= T_MAX_C)) return STATUS_ERR_PARAM;  // also catches NaN

  *t_dc = (int16_t)lroundf(t_c * 10.0f);
  return STATUS_OK;
}
