// Sensor de humedad de suelo analógico, alimentado desde un GPIO.
#include "suelo.h"

#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_rom_sys.h"
#include "config.h"

_Static_assert(ADC_SECO != ADC_MOJADO, "ADC_SECO y ADC_MOJADO no pueden ser iguales");

static gpio_num_t s_pin_vcc;
static adc_oneshot_unit_handle_t s_adc;
static adc_channel_t s_canal;

void suelo_init(gpio_num_t pin_adc, gpio_num_t pin_vcc)
{
    s_pin_vcc = pin_vcc;

    // Tras un deep sleep hay que liberar el "hold" del pin de alimentación
    gpio_deep_sleep_hold_dis();
    gpio_hold_dis(pin_vcc);

    gpio_reset_pin(pin_vcc);
    gpio_set_direction(pin_vcc, GPIO_MODE_OUTPUT);
    gpio_set_level(pin_vcc, 0);  // sensor apagado

    adc_unit_t unidad;
    ESP_ERROR_CHECK(adc_oneshot_io_to_channel(pin_adc, &unidad, &s_canal));
    adc_oneshot_unit_init_cfg_t ucfg = {.unit_id = unidad};
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&ucfg, &s_adc));
    adc_oneshot_chan_cfg_t ccfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, s_canal, &ccfg));
}

float suelo_leer(int *raw_medio)
{
    gpio_set_level(s_pin_vcc, 1);  // enciende el sensor
    vTaskDelay(pdMS_TO_TICKS(SUELO_ESTABILIZAR_MS));

    long suma = 0;
    int validas = 0;
    for (int i = 0; i < 16; i++) {
        int v = 0;
        if (adc_oneshot_read(s_adc, s_canal, &v) == ESP_OK) {
            suma += v;
            validas++;
        }
        esp_rom_delay_us(2000);
    }
    gpio_set_level(s_pin_vcc, 0);  // apaga el sensor

    if (validas == 0) {
        *raw_medio = -1;
        return NAN;
    }
    int raw = (int)(suma / validas);
    *raw_medio = raw;

    float pct = (float)(ADC_SECO - raw) * 100.0f / (float)(ADC_SECO - ADC_MOJADO);
    if (pct < 0.0f) pct = 0.0f;
    if (pct > 100.0f) pct = 100.0f;
    return pct;
}

void suelo_preparar_sleep(void)
{
    gpio_set_level(s_pin_vcc, 0);
    gpio_hold_en(s_pin_vcc);        // mantiene el pin a 0...
    gpio_deep_sleep_hold_en();      // ...también durante el deep sleep
}
