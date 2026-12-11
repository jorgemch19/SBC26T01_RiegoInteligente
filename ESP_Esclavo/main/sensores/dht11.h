#pragma once

#include <stdbool.h>
#include "driver/gpio.h"

void dht11_init(gpio_num_t pin);

// Lee la temperatura en °C. Devuelve false si falla (timeout o checksum).
// El DHT11 necesita >= 1 s entre lecturas.
bool dht11_leer(float *temperatura);
