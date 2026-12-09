#include "adc.h"
#include <avr/interrupt.h>

static void (*adc_callback)(uint16_t) = 0;

inline void ADC_select_channel(adc_channel_t channel){
    ADMUX &= 0b11110000; // delete prev channel selection
    ADMUX |= channel;
}

inline void ADC_start_conversion(void){
    ADCSRA |= (1 << ADSC);
}

inline uint16_t ADC_fetch_conversion(void){
    /*ADC liefert 10bit Ergebnis aber Register haben nur 8 bit. Deswegen ist das Ergebnis in 2 Register so aufgeteilt:
    ADCL mit den unteren 8 bit
    ADCH mit den oberen 2 bit
    */
    // NOTE: C does not fix the evaluation order of the two operands of '|';
    // avr-gcc currently reads ADCL first (see docs/to-fix).
    return ADCL/*unteren 8 bit und mus nach datenblatt zuerst gelesen werden weil sonst 'alter ADC' wert*/ | (ADCH<<8)/*oberen 2 Bit von ADCH*/;
}

void ADC_init(void){
    ADMUX |= (1<<REFS0);

    ADCSRA |= (1<<ADPS2) | (1<<ADPS1) | (1<<ADPS0); // Prescaler

    ADCSRA |= (1 << ADEN);
}


status_t ADC_poll(adc_channel_t channel, uint16_t *result){
    ADC_select_channel(channel);
    ADC_start_conversion();

    uint16_t timeout = 10000; // datasheet: worst case ~25 ADC clock cycles per conversion
    while ((ADCSRA & (1<<ADSC)) && --timeout){/*wait for conversion to end and do nothing*/}

    if (timeout == 0){
        return STATUS_ERR_TIMEOUT;
    }

    *result = ADC_fetch_conversion();
    return STATUS_OK;
}

// Ends with sei(): enables global interrupts even if they were off before
void ADC_enable_interrupt(void){
    cli();
    ADCSRA |= (1<<ADIE);
    sei();
}

inline void ADC_disable_interrupt(void)
{
    ADCSRA &=(uint8_t) ~(1 << ADIE);
}

void ADC_set_callback(void (func)(uint16_t)){
    adc_callback = func;
}

void ADC_handle_Interrupt(void){
    if (adc_callback!=0){
        uint16_t adcval = ADC_fetch_conversion();
        adc_callback(adcval);
    }
}

ISR(ADC_vect){
  ADC_handle_Interrupt();
}