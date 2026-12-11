#pragma once

#include "driver/gpio.h"

// pin_adc: salida analógica del sensor (ADC1). pin_vcc: GPIO que lo alimenta.
void suelo_init(gpio_num_t pin_adc, gpio_num_t pin_vcc);

// Enciende el sensor, mide (media de 16 muestras) y lo apaga.
// Devuelve la humedad en % (NAN si falla) y el valor ADC medio en *raw_medio.
float suelo_leer(int *raw_medio);

// Deja el pin de alimentación a 0 y lo mantiene así durante el deep sleep.
void suelo_preparar_sleep(void);
