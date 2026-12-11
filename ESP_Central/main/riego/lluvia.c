// Sensor de lluvia: placa con pistas metálicas expuestas + módulo comparador (salida analógica AO).
//
// Se mide POR PULSOS: el sensor solo se alimenta unos milisegundos cada PERIODO_MS.
// Con alimentación continua, la corriente por las pistas mojadas las corroe (sulfatación)
// en poco tiempo; así pasa corriente menos del 1 % del tiempo.
//
// Conexiones:  VCC -> PIN_LLUVIA_VCC (un GPIO),  GND -> GND,  AO -> PIN_LLUVIA_ADC
// Mojado = valor ADC BAJO;  seco = valor ADC ALTO (cerca de 4095).
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "riego.h"
#include "lluvia.h"

static const char *TAG = "lluvia";

// ---------- Pines (ESP32) ----------
#define PIN_LLUVIA_ADC        GPIO_NUM_34   // AO del sensor. Debe ser ADC1 (GPIO32-39): ADC2 no
                                            // se puede usar con el WiFi activo
#define PIN_LLUVIA_VCC        GPIO_NUM_26   // alimenta el sensor solo durante la medida

// ---------- Pulsos ----------
#define PERIODO_MS            5000          // cada cuánto se mide
#define PULSO_ESTABILIZAR_MS  30            // sensor encendido antes de leer

// ---------- Umbrales (valor ADC crudo, 0-4095): CALIBRAR con tu sensor ----------
// Con histéresis: se declara lluvia por debajo de RAW_LLUEVE y se declara seco
// solo por encima de RAW_SECO (la placa tarda en secarse y así no parpadea).
#define RAW_LLUEVE            3000
#define RAW_SECO              3400
#define LECTURAS_PARA_LLUVIA  2             // lecturas seguidas para confirmar lluvia
#define LECTURAS_PARA_SECO    3             // lecturas seguidas para confirmar que ya no llueve

// Pon 0 cuando el sensor esté calibrado (deja de mostrar el valor en cada pulso)
#define MOSTRAR_RAW           1

static adc_oneshot_unit_handle_t s_adc;
static adc_channel_t s_canal;
static volatile bool s_llueve = false;

// Un pulso: enciende el sensor, mide (media de 8 muestras) y lo apaga. Devuelve -1 si falla.
static int medir_pulso(void)
{
    gpio_set_level(PIN_LLUVIA_VCC, 1);
    vTaskDelay(pdMS_TO_TICKS(PULSO_ESTABILIZAR_MS));

    long suma = 0;
    int validas = 0;
    for (int i = 0; i < 8; i++) {
        int v = 0;
        if (adc_oneshot_read(s_adc, s_canal, &v) == ESP_OK) {
            suma += v;
            validas++;
        }
        esp_rom_delay_us(500);
    }
    gpio_set_level(PIN_LLUVIA_VCC, 0);

    return validas ? (int)(suma / validas) : -1;
}

static void cambiar_estado(bool llueve)
{
    s_llueve = llueve;
    riego_lluvia_cambio(llueve);   // la lógica de riego decide qué hacer
}

static void tarea_lluvia(void *arg)
{
    int seguidas_mojado = 0;
    int seguidas_seco = 0;

    while (1) {
        int raw = medir_pulso();
        if (raw < 0) {
            ESP_LOGW(TAG, "Fallo al leer el sensor de lluvia");
        } else {
#if MOSTRAR_RAW
            ESP_LOGI(TAG, "raw=%d (%s)", raw, s_llueve ? "lluvia" : "seco");
#endif
            if (!s_llueve) {
                if (raw < RAW_LLUEVE) {
                    if (++seguidas_mojado >= LECTURAS_PARA_LLUVIA) {
                        seguidas_mojado = 0;
                        cambiar_estado(true);
                    }
                } else {
                    seguidas_mojado = 0;
                }
            } else {
                if (raw > RAW_SECO) {
                    if (++seguidas_seco >= LECTURAS_PARA_SECO) {
                        seguidas_seco = 0;
                        cambiar_estado(false);
                    }
                } else {
                    seguidas_seco = 0;
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(PERIODO_MS));
    }
}

bool lluvia_detectada(void)
{
    return s_llueve;
}

void lluvia_iniciar(void)
{
    gpio_reset_pin(PIN_LLUVIA_VCC);
    gpio_set_direction(PIN_LLUVIA_VCC, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_LLUVIA_VCC, 0);   // sensor apagado

    adc_unit_t unidad;
    ESP_ERROR_CHECK(adc_oneshot_io_to_channel(PIN_LLUVIA_ADC, &unidad, &s_canal));
    adc_oneshot_unit_init_cfg_t ucfg = {.unit_id = unidad};
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&ucfg, &s_adc));
    adc_oneshot_chan_cfg_t ccfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, s_canal, &ccfg));

    xTaskCreate(tarea_lluvia, "lluvia", 4096, NULL, 4, NULL);
}
