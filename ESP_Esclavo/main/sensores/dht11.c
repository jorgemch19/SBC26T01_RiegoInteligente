// Driver mínimo de DHT11 por bit-banging (solo temperatura).
#include "dht11.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_rom_sys.h"
#include "sdkconfig.h"

static gpio_num_t s_pin;

// Espera mientras la línea esté en 'nivel'. Devuelve la duración aprox. en µs,
// o -1 si se supera el timeout.
static int esperar_nivel(int nivel, int timeout_us)
{
    int t = 0;
    while (gpio_get_level(s_pin) == nivel) {
        if (++t > timeout_us) {
            return -1;
        }
        esp_rom_delay_us(1);
    }
    return t;
}

void dht11_init(gpio_num_t pin)
{
    s_pin = pin;
    gpio_reset_pin(pin);
    gpio_set_direction(pin, GPIO_MODE_INPUT_OUTPUT_OD);
    gpio_set_pull_mode(pin, GPIO_PULLUP_ONLY);
    gpio_set_level(pin, 1);
}

bool dht11_leer(float *temperatura)
{
    static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    uint8_t d[5] = {0};
    bool ok = true;

    // Señal de inicio: línea a 0 durante >= 18 ms
    gpio_set_level(s_pin, 0);
    esp_rom_delay_us(20000);

    // Lectura de los 40 bits: temporización crítica, sin interrupciones
    portENTER_CRITICAL(&mux);
    gpio_set_level(s_pin, 1);
    esp_rom_delay_us(10);
    // Respuesta del sensor: baja ~80 µs, sube ~80 µs
    if (esperar_nivel(1, 100) < 0 ||
        esperar_nivel(0, 100) < 0 ||
        esperar_nivel(1, 100) < 0) {
        ok = false;
    }
    // Cada bit: ~50 µs a 0 y luego a 1 (~27 µs = bit 0, ~70 µs = bit 1)
    for (int i = 0; ok && i < 40; i++) {
        int t_bajo = esperar_nivel(0, 100);
        int t_alto = esperar_nivel(1, 120);
        if (t_bajo < 0 || t_alto < 0) {
            ok = false;
            break;
        }
        d[i / 8] <<= 1;
        if (t_alto > t_bajo) {
            d[i / 8] |= 1;
        }
    }
    portEXIT_CRITICAL(&mux);

    if (!ok) {
        return false;
    }
    if (((d[0] + d[1] + d[2] + d[3]) & 0xFF) != d[4]) {
        return false;  // checksum incorrecto
    }
#if CONFIG_NODO_WOKWI
    // Wokwi solo tiene DHT22: temperatura en décimas de grado, bit 15 = signo
    float t = (((d[2] & 0x7F) << 8) | d[3]) / 10.0f;
    *temperatura = (d[2] & 0x80) ? -t : t;
#else
    *temperatura = d[2] + d[3] / 10.0f;
#endif
    return true;
}
