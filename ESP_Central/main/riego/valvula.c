// valvula.c - Control de las electroválvulas mediante relés (relé activo con 1).
#include "valvula.h"

#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sdkconfig.h"

static const char *TAG = "valvula";

#define NIVEL_ABIERTA 1
#define NIVEL_CERRADA 0

_Static_assert(CONFIG_VALVULA_TIEMPO_MAX_S >= CONFIG_VALVULA_TIEMPO_MIN_S,
               "menuconfig: el tiempo maximo de valvula debe ser >= que el minimo");

static const gpio_num_t s_pin[NUM_VALVULAS] = {
    CONFIG_VALVULA1_GPIO,   // Zona 1: relé de la válvula
    CONFIG_VALVULA2_GPIO,   // Zona 2: LED de prueba
};
static bool s_abierta[NUM_VALVULAS];
static esp_timer_handle_t s_temporizador[NUM_VALVULAS];
static SemaphoreHandle_t s_mutex;   // las válvulas se usan desde varias tareas
static bool s_bloqueadas;           // true mientras llueve
static valvula_aviso_t s_aviso = NULL;   // se llama con el mutex cogido (ver valvula.h)

void valvula_al_cambiar(valvula_aviso_t aviso)
{
    s_aviso = aviso;
}

// Cierra sin coger el mutex (quien llama ya lo tiene).
static void cerrar_sin_mutex(int zona)
{
    esp_timer_stop(s_temporizador[zona]);   // da error si no estaba en marcha; no importa
    gpio_set_level(s_pin[zona], NIVEL_CERRADA);
    bool estaba_abierta = s_abierta[zona];
    s_abierta[zona] = false;
    if (estaba_abierta) {
        ESP_LOGI(TAG, "Zona %d: válvula CERRADA", zona + 1);
        if (s_aviso) s_aviso(zona, false);
    }
}

// Se ejecuta cuando se acaba el tiempo de riego: cierra la válvula.
static void fin_de_tiempo(void *arg)
{
    int zona = (int)(intptr_t)arg;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    // Si alguien la reabrió justo ahora, el temporizador vuelve a estar en marcha: no cerrar.
    if (!esp_timer_is_active(s_temporizador[zona])) {
        ESP_LOGI(TAG, "Zona %d: tiempo cumplido", zona + 1);
        cerrar_sin_mutex(zona);
    }
    xSemaphoreGive(s_mutex);
}

void valvula_iniciar(void)
{
    s_mutex = xSemaphoreCreateMutex();
    for (int i = 0; i < NUM_VALVULAS; i++) {
        // Primero el nivel de reposo y luego la configuración como salida.
        gpio_set_level(s_pin[i], NIVEL_CERRADA);
        gpio_config_t cfg = {
            .pin_bit_mask = 1ULL << s_pin[i],
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        ESP_ERROR_CHECK(gpio_config(&cfg));
        gpio_set_level(s_pin[i], NIVEL_CERRADA);
        s_abierta[i] = false;

        const esp_timer_create_args_t args = {
            .callback = fin_de_tiempo,
            .arg = (void *)(intptr_t)i,
            .name = "valvula",
        };
        ESP_ERROR_CHECK(esp_timer_create(&args, &s_temporizador[i]));
    }
    ESP_LOGI(TAG, "Válvulas cerradas (zona 1 en GPIO%d, zona 2 en GPIO%d)",
             CONFIG_VALVULA1_GPIO, CONFIG_VALVULA2_GPIO);
}

bool valvula_existe(int zona)
{
    return zona >= 0 && zona < NUM_VALVULAS;
}

esp_err_t valvula_abrir(int zona, uint32_t segundos)
{
    if (!valvula_existe(zona)) {
        ESP_LOGW(TAG, "Zona %d: no tiene válvula", zona + 1);
        return ESP_ERR_NOT_FOUND;
    }
    if (segundos < CONFIG_VALVULA_TIEMPO_MIN_S) {
        ESP_LOGW(TAG, "Zona %d: %lu s es menos del mínimo (%d s), no se abre",
                 zona + 1, (unsigned long)segundos, CONFIG_VALVULA_TIEMPO_MIN_S);
        return ESP_ERR_INVALID_ARG;
    }
    if (segundos > CONFIG_VALVULA_TIEMPO_MAX_S) {
        ESP_LOGW(TAG, "Zona %d: %lu s supera el máximo, se riegan %d s",
                 zona + 1, (unsigned long)segundos, CONFIG_VALVULA_TIEMPO_MAX_S);
        segundos = CONFIG_VALVULA_TIEMPO_MAX_S;
    }

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (s_bloqueadas) {
        xSemaphoreGive(s_mutex);
        ESP_LOGW(TAG, "Zona %d: válvulas bloqueadas por lluvia, no se abre", zona + 1);
        return ESP_ERR_INVALID_STATE;
    }
    // Solo una válvula abierta a la vez (para no perder presión).
    for (int i = 0; i < NUM_VALVULAS; i++) {
        if (i != zona) cerrar_sin_mutex(i);
    }
    // Primero el temporizador: si fallara, la válvula no llega a abrirse.
    esp_timer_stop(s_temporizador[zona]);   // si ya estaba abierta, la cuenta empieza de nuevo
    esp_err_t err = esp_timer_start_once(s_temporizador[zona], (uint64_t)segundos * 1000000ULL);
    if (err == ESP_OK) {
        gpio_set_level(s_pin[zona], NIVEL_ABIERTA);
        s_abierta[zona] = true;
        if (s_aviso) s_aviso(zona, true);
        ESP_LOGI(TAG, "Zona %d: válvula ABIERTA durante %lu s", zona + 1, (unsigned long)segundos);
    } else {
        ESP_LOGE(TAG, "Zona %d: no se pudo iniciar el temporizador (%s)", zona + 1, esp_err_to_name(err));
        cerrar_sin_mutex(zona);   // por si ya estaba abierta: no dejarla sin temporizador
    }
    xSemaphoreGive(s_mutex);
    return err;
}

void valvula_cerrar(int zona)
{
    if (!valvula_existe(zona)) return;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    cerrar_sin_mutex(zona);
    xSemaphoreGive(s_mutex);
}

void valvula_bloquear(bool bloquear)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_bloqueadas = bloquear;
    if (bloquear) {
        for (int i = 0; i < NUM_VALVULAS; i++) {
            cerrar_sin_mutex(i);
        }
    }
    xSemaphoreGive(s_mutex);
    ESP_LOGI(TAG, "%s", bloquear ? "Válvulas bloqueadas (todas cerradas)" : "Válvulas desbloqueadas");
}

bool valvula_abierta(int zona)
{
    return valvula_existe(zona) && s_abierta[zona];
}
