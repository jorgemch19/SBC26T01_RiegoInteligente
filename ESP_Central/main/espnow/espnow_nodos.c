// Recepción de los nodos esclavos por ESP-NOW en modo Long Range.
// Cada esclavo despierta cada cierto tiempo, toma varias lecturas y las envía juntas.
// Aquí se confirma la recepción (ACK, para que el esclavo pueda volver a dormir)
// y se sube la media de las lecturas a ThingsBoard.
//
// Nodo N -> "Zona N". Una zona nueva se da de alta sola en ThingsBoard (ver zonas.c).
#include <string.h>
#include <math.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_now.h"
#include "zonas.h"
#include "protocolo.h"
#include "tb_gateway.h"
#include "espnow_nodos.h"

static const char *TAG = "espnow";

// Velocidad Long Range (la misma que usan los esclavos)
#define LR_RATE  WIFI_PHY_RATE_LORA_250K

typedef struct {
    uint8_t mac[6];          // MAC del esclavo que ha enviado el paquete
    paquete_datos_t pkt;
} entrada_t;

static QueueHandle_t s_cola;

// Último ciclo procesado de cada zona (para ignorar reenvíos del mismo paquete)
static uint32_t s_ultimo_ciclo[MAX_ZONAS];
static bool s_hay_ciclo[MAX_ZONAS];

// Se ejecuta en la tarea del WiFi: solo valida y copia el paquete a una cola
static void al_recibir(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    if (len < (int)TAM_PAQUETE_DATOS(1) || len > (int)sizeof(paquete_datos_t)) {
        return;
    }
    entrada_t e = {0};
    memcpy(e.mac, info->src_addr, sizeof(e.mac));
    memcpy(&e.pkt, data, len);

    if (e.pkt.n_lecturas < 1 || e.pkt.n_lecturas > MAX_LECTURAS ||
        len != (int)TAM_PAQUETE_DATOS(e.pkt.n_lecturas)) {
        return;
    }
    xQueueSend(s_cola, &e, 0);
}

// Registra al esclavo como peer (si no lo estaba) y fija la velocidad LR hacia él
static esp_err_t registrar_peer(const uint8_t *mac)
{
    if (!esp_now_is_peer_exist(mac)) {
        esp_now_peer_info_t peer = {0};
        memcpy(peer.peer_addr, mac, ESP_NOW_ETH_ALEN);
        peer.channel = 0;            // 0 = canal actual (el del router)
        peer.ifidx = WIFI_IF_STA;
        peer.encrypt = false;
        esp_err_t r = esp_now_add_peer(&peer);
        if (r != ESP_OK) {
            return r;
        }
    }
    esp_now_rate_config_t rate = {
        .phymode = WIFI_PHY_MODE_LR,
        .rate = LR_RATE,
        .ersu = false,
        .dcm = false,
    };
    return esp_now_set_peer_rate_config(mac, &rate);
}

static void enviar_ack(const uint8_t *mac, uint8_t id_nodo, uint32_t ciclo)
{
    esp_err_t r = registrar_peer(mac);
    if (r != ESP_OK) {
        ESP_LOGW(TAG, "No se pudo registrar al nodo %u: %s", id_nodo, esp_err_to_name(r));
        return;
    }
    paquete_ack_t ack = {.id_nodo = id_nodo, .ciclo = ciclo};
    r = esp_now_send(mac, (const uint8_t *)&ack, sizeof(ack));
    if (r != ESP_OK) {
        ESP_LOGW(TAG, "No se pudo confirmar al nodo %u: %s", id_nodo, esp_err_to_name(r));
    }
}

// Media de las lecturas válidas y envío a ThingsBoard
static void procesar_paquete(int zona, const paquete_datos_t *p)
{
    float suma_t = 0.0f, suma_h = 0.0f;
    int n_t = 0, n_h = 0;

    for (int i = 0; i < p->n_lecturas; i++) {
        float t = p->lecturas[i].temperatura;
        float h = p->lecturas[i].humedad_suelo;
        ESP_LOGD(TAG, "  [%d] temp=%.1f C, suelo=%.1f %%", i + 1, t, h);
        if (!isnan(t)) { suma_t += t; n_t++; }
        if (!isnan(h)) { suma_h += h; n_h++; }
    }
    float t_media = n_t ? suma_t / n_t : NAN;
    float h_media = n_h ? suma_h / n_h : NAN;

    ESP_LOGI(TAG, "%s (nodo %u, ciclo %" PRIu32 "): %u lecturas, temp media=%.1f C, suelo medio=%.1f %%",
             zonas_nombre(zona), p->id_nodo, p->ciclo, p->n_lecturas, t_media, h_media);

    // Si un sensor falló en todas las lecturas llega NAN y tb_enviar_zona no lo envía
    tb_enviar_zona(zona, t_media, h_media);
}

static void tarea_espnow(void *arg)
{
    entrada_t e;
    while (1) {
        if (xQueueReceive(s_cola, &e, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        int zona = (int)e.pkt.id_nodo - 1;
        if (zona < 0 || zona >= MAX_ZONAS) {
            ESP_LOGW(TAG, "Paquete de un nodo desconocido (%u), se ignora", e.pkt.id_nodo);
            continue;
        }

        // 1) Confirmar SIEMPRE (también los reenvíos), para que el esclavo pueda dormir
        enviar_ack(e.mac, e.pkt.id_nodo, e.pkt.ciclo);

        // 2) Procesar solo si no es un reenvío de un ciclo ya recibido
        if (s_hay_ciclo[zona] && s_ultimo_ciclo[zona] == e.pkt.ciclo) {
            ESP_LOGI(TAG, "%s: ciclo %" PRIu32 " repetido, solo se confirma", zonas_nombre(zona),
                     e.pkt.ciclo);
            continue;
        }
        s_hay_ciclo[zona] = true;
        s_ultimo_ciclo[zona] = e.pkt.ciclo;

        procesar_paquete(zona, &e.pkt);
    }
}

void espnow_nodos_iniciar(void)
{
    s_cola = xQueueCreate(6, sizeof(entrada_t));
    ESP_ERROR_CHECK(esp_now_init());
    ESP_ERROR_CHECK(esp_now_register_recv_cb(al_recibir));
    xTaskCreate(tarea_espnow, "espnow_nodos", 4096, NULL, 5, NULL);

    // Con el WiFi conectado, ESP-NOW usa el canal del router: los esclavos deben usar el mismo
    uint8_t canal;
    wifi_second_chan_t secundario;
    esp_wifi_get_channel(&canal, &secundario);
    ESP_LOGI(TAG, "ESP-NOW listo. Canal del router: %u (el canal de los esclavos en menuconfig debe ser %u)",
             canal, canal);
}
