// NODO ESCLAVO - ESP-NOW Long Range con deep sleep (ESP-IDF v5.x)
//
// Ciclo:
//   1. Despierta (timer RTC).
//   2. Durante VENTANA_LECTURA_MS toma NUM_LECTURAS lecturas (DHT11 + suelo) con la radio apagada.
//   3. Enciende la radio y envía todas las lecturas al central.
//   4. Si el central confirma la recepción -> deep sleep SLEEP_S segundos.
//      Si no confirma -> sigue activo y reenvía hasta que confirme.

#include <string.h>
#include <math.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "protocolo.h"
#include "radio.h"
#include "config.h"
#include "dht11.h"
#include "suelo.h"
#include "sueno.h"

static const char *TAG = "ESCLAVO";

_Static_assert(ID_NODO >= 1 && ID_NODO <= MAX_NODOS, "ID_NODO fuera de rango");
_Static_assert(NUM_LECTURAS >= 1 && NUM_LECTURAS <= MAX_LECTURAS, "NUM_LECTURAS fuera de rango");
_Static_assert(VENTANA_LECTURA_MS / NUM_LECTURAS >= 1100,
               "El DHT11 necesita >= 1 s entre lecturas: sube la ventana o baja NUM_LECTURAS");

static const uint8_t mac_central[6] = MAC_CENTRAL_INIT;

RTC_DATA_ATTR static uint8_t canal_central = CANAL_WIFI;

// Número del ciclo actual (lo guarda sueno.c entre deep sleeps)
static uint32_t ciclo;

static paquete_datos_t paquete;
static QueueHandle_t cola_ack;

// ---------------- Recepción de la confirmación del central ----------------
static void al_recibir(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    if (len != sizeof(paquete_ack_t)) {
        return;
    }
    paquete_ack_t ack;
    memcpy(&ack, data, sizeof(ack));
    xQueueSend(cola_ack, &ack, 0);
}

// Espera la confirmación del ciclo indicado. Ignora confirmaciones de otros ciclos.
static bool esperar_ack(uint32_t ciclo_esperado, TickType_t timeout)
{
    const TickType_t t0 = xTaskGetTickCount();
    paquete_ack_t ack;

    while (1) {
        TickType_t usado = xTaskGetTickCount() - t0;
        if (usado >= timeout) {
            return false;
        }
        if (xQueueReceive(cola_ack, &ack, timeout - usado) == pdTRUE) {
            if (ack.id_nodo == ID_NODO && ack.ciclo == ciclo_esperado) {
                return true;
            }
        }
    }
}

// ---------------- Lecturas ----------------
static void recoger_lecturas(void)
{
    const uint32_t intervalo_ms = VENTANA_LECTURA_MS / NUM_LECTURAS;
    const TickType_t periodo = pdMS_TO_TICKS(intervalo_ms);
    TickType_t t_ref = xTaskGetTickCount();

    paquete.id_nodo = ID_NODO;
    paquete.ciclo = ciclo;
    paquete.n_lecturas = NUM_LECTURAS;
    paquete.intervalo_ms = (uint16_t)intervalo_ms;

    for (int i = 0; i < NUM_LECTURAS; i++) {
        float temp = NAN;
        if (!dht11_leer(&temp)) {
            temp = NAN;
            ESP_LOGW(TAG, "Fallo al leer el DHT11");
        }

        int raw = 0;
        float suelo = suelo_leer(&raw);

        paquete.lecturas[i].temperatura = temp;
        paquete.lecturas[i].humedad_suelo = suelo;
        ESP_LOGI(TAG, "Lectura %d/%d: temp=%.1f C, suelo=%.1f %% (raw=%d)",
                 i + 1, NUM_LECTURAS, temp, suelo, raw);

        vTaskDelayUntil(&t_ref, periodo);  // cadencia fija entre lecturas
    }
}

// ---------------- Envío con confirmación ---------------- y busqueda canal

static bool enviar_en_canal(uint8_t canal, uint32_t espera_ms)
{
    if (radio_set_canal(canal) != ESP_OK) {
        return false;
    }
    xQueueReset(cola_ack);  // descarta confirmaciones recibidas en otro canal
    esp_err_t r = radio_enviar(mac_central, &paquete, TAM_PAQUETE_DATOS(paquete.n_lecturas));
    if (r != ESP_OK) {
        ESP_LOGW(TAG, "Canal %u: error al enviar (%s)", canal, esp_err_to_name(r));
        return false;
    }
    return esperar_ack(paquete.ciclo, pdMS_TO_TICKS(espera_ms));
}



// Cada vuelta: canal conocido -> búsqueda en los demás canales -> espera REINTENTO_MS.
// Devuelve true si el central confirmó. Con MAX_ACTIVO_MS = 0 no vuelve hasta que confirme.
static bool enviar_hasta_confirmar(void)
{
#if MAX_ACTIVO_MS > 0
    const int64_t t_inicio = esp_timer_get_time();
#endif

    xQueueReset(cola_ack);
    while (1) {
        // 1) Canal conocido
        for (int i = 0; i < 2; i++) {
            ESP_LOGI(TAG, "Envío ciclo %" PRIu32 " por el canal %u (intento %d)",
                     paquete.ciclo, canal_central, i + 1);
            if (enviar_en_canal(canal_central, SCAN_ACK_MS)) {
                ESP_LOGI(TAG, "El central ha confirmado la recepción");
                return true;
            }
        }

        // 2) Búsqueda del central en los demás canales
        ESP_LOGW(TAG, "Sin respuesta en el canal %u: busco al central en los demás canales",
                 canal_central);
        for (uint8_t ch = CANAL_MIN; ch <= CANAL_MAX; ch++) {
            if (ch == canal_central) {
                continue;
            }
            if (enviar_en_canal(ch, SCAN_ACK_MS)) {
                ESP_LOGI(TAG, "Central encontrado en el canal %u (antes %u)", ch, canal_central);
                canal_central = ch;  // se recuerda para los próximos ciclos
                return true;
            }
        }

#if MAX_ACTIVO_MS > 0
        if ((esp_timer_get_time() - t_inicio) / 1000 > MAX_ACTIVO_MS) {
            ESP_LOGE(TAG, "Sin confirmación del central tras %d ms: me rindo y duermo", MAX_ACTIVO_MS);
            return false;
        }
#endif
        ESP_LOGW(TAG, "Sin confirmación del central: reintento en %d ms", REINTENTO_MS);
        vTaskDelay(pdMS_TO_TICKS(REINTENTO_MS));
        // En la siguiente vuelta se prueba otra vez el canal conocido, por si el central ha vuelto
    }
}

void app_main(void)
{
    ciclo = sueno_nuevo_ciclo();

    ESP_LOGI(TAG, "Nodo %d, ciclo %" PRIu32 " (%s)", ID_NODO, ciclo,
             sueno_desperto_por_timer() ? "despierta del sleep" : "arranque en frío");

    cola_ack = xQueueCreate(4, sizeof(paquete_ack_t));

    dht11_init(PIN_DHT11);
    suelo_init(PIN_SUELO, PIN_SUELO_VCC);

    // 1) Lecturas con la radio apagada (ahorra consumo durante los 15 s)
    recoger_lecturas();

    // 2) Radio: envío y confirmación
    radio_init(NULL, CONFIG_ESPNOW_CANAL, al_recibir);
    ESP_ERROR_CHECK(radio_add_peer(mac_central));
    enviar_hasta_confirmar();

    // 3) A dormir
    radio_apagar();
    suelo_preparar_sleep();  // sensor de suelo apagado durante el sleep
    sueno_dormir(SLEEP_S);
}
