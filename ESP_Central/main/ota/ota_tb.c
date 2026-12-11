#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <strings.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "cJSON.h"
#include "ota.h"
#include "ota_github.h"
#include "ota_tb.h"

static const char *TAG = "ota_tb";

#define TIMEOUT_BLOQUE_MS   30000
#define NVS_NAMESPACE       "ota"
#define NVS_CLAVE_VERSION   "tb_version"

static esp_mqtt_client_handle_t s_cli;

static char s_fw_titulo[64];
static char s_fw_version[32];
static char s_fw_checksum[130];
static size_t s_fw_size;
static char s_version_fallida[32];

static bool s_descargando = false;
static int s_req_id = 0;
static int s_chunk_pedido = 0;
static bool s_en_bloque = false;
static int s_ultimo_pct = -1;
static esp_timer_handle_t s_timer;

static void publicar(const char *topic, const char *json)
{
    if (s_cli != NULL) esp_mqtt_client_publish(s_cli, topic, json, 0, 1, 0);
}

static void telemetria(const char *json)
{
    publicar("v1/devices/me/telemetry", json);
}

static void estado_fw(const char *estado, const char *error)
{
    char json[160];
    if (error != NULL) {
        snprintf(json, sizeof(json), "{\"fw_state\":\"%s\",\"fw_error\":\"%s\"}", estado, error);
    } else {
        snprintf(json, sizeof(json), "{\"fw_state\":\"%s\"}", estado);
    }
    telemetria(json);
    ESP_LOGI(TAG, "fw_state = %s%s%s", estado, error ? " - " : "", error ? error : "");
}

static void pedir_bloque(int n)
{
    char topic[64], payload[12];
    snprintf(topic, sizeof(topic), "v2/fw/request/%d/chunk/%d", s_req_id, n);
    snprintf(payload, sizeof(payload), "%d", CONFIG_OTA_TB_CHUNK);
    publicar(topic, payload);
    esp_timer_stop(s_timer);
    esp_timer_start_once(s_timer, TIMEOUT_BLOQUE_MS * 1000ULL);
}

static void abortar(const char *motivo)
{
    esp_timer_stop(s_timer);
    if (s_descargando) {
        ota_cancelar();
        snprintf(s_version_fallida, sizeof(s_version_fallida), "%s", s_fw_version);
        s_descargando = false;
        s_en_bloque = false;
        estado_fw("FAILED", motivo);
    }
}

static void al_timeout(void *arg)
{
    ESP_LOGE(TAG, "Sin respuesta de ThingsBoard pidiendo el bloque %d", s_chunk_pedido);
    abortar("timeout");
}

// Verifica y marca el firmware. En una tarea aparte porque tarda unos segundos
// y no se debe bloquear la tarea MQTT.
static void tarea_finalizar(void *arg)
{
    esp_timer_stop(s_timer);
    estado_fw("DOWNLOADED", NULL);

    const char *sha = strlen(s_fw_checksum) == 64 ? s_fw_checksum : NULL;
    esp_err_t r = ota_terminar(sha);
    s_descargando = false;
    if (r != ESP_OK) {
        snprintf(s_version_fallida, sizeof(s_version_fallida), "%s", s_fw_version);
        ota_cancelar();
        estado_fw("FAILED", r == ESP_ERR_INVALID_CRC ? "checksum" : "verificacion");
        vTaskDelete(NULL);
    }
    estado_fw("VERIFIED", NULL);

    // Para informar de UPDATED (o FAILED si hace rollback) tras el reinicio
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, NVS_CLAVE_VERSION, s_fw_version);
        nvs_commit(h);
        nvs_close(h);
    }
    estado_fw("UPDATING", NULL);
    ota_reiniciar_cuando_seguro();
    vTaskDelete(NULL);
}

static void empezar_descarga(void)
{
    if (s_descargando || ota_en_curso()) {
        ESP_LOGW(TAG, "Ya hay una actualización en curso: se ignora el aviso");
        return;
    }
    if (strcmp(s_fw_version, s_version_fallida) == 0) {
        ESP_LOGW(TAG, "La %s ya falló antes: no se reintenta hasta reiniciar", s_fw_version);
        return;
    }
    if (strlen(s_fw_checksum) != 64) {
        ESP_LOGW(TAG, "Sin SHA-256 en el paquete (¿se subió con otro algoritmo?)");
        // No se instala sin poder comprobar el firmware
        estado_fw("FAILED", "usar SHA256");
        snprintf(s_version_fallida, sizeof(s_version_fallida), "%s", s_fw_version);
        return;
    }

    ESP_LOGW(TAG, "ThingsBoard ofrece %s %s (actual %s)", s_fw_titulo, s_fw_version, ota_version_actual());
    if (!ota_empezar(OTA_ORIGEN_THINGSBOARD, s_fw_size)) {
        estado_fw("FAILED", "sin espacio o no valido");
        snprintf(s_version_fallida, sizeof(s_version_fallida), "%s", s_fw_version);
        return;
    }
    s_req_id++;
    s_chunk_pedido = 0;
    s_ultimo_pct = -1;
    s_en_bloque = false;
    s_descargando = true;
    estado_fw("DOWNLOADING", NULL);
    pedir_bloque(0);
}

static void procesar_atributos(const char *data, int len)
{
    cJSON *raiz = cJSON_ParseWithLength(data, len);
    if (raiz == NULL) return;
    const cJSON *sh = cJSON_GetObjectItem(raiz, "shared");
    const cJSON *a = cJSON_IsObject(sh) ? sh : raiz;

    const cJSON *ver = cJSON_GetObjectItem(a, "fw_version");
    if (cJSON_IsString(ver)) {
        const cJSON *tit = cJSON_GetObjectItem(a, "fw_title");
        const cJSON *tam = cJSON_GetObjectItem(a, "fw_size");
        const cJSON *sum = cJSON_GetObjectItem(a, "fw_checksum");
        const cJSON *alg = cJSON_GetObjectItem(a, "fw_checksum_algorithm");

        snprintf(s_fw_version, sizeof(s_fw_version), "%s", ver->valuestring);
        snprintf(s_fw_titulo, sizeof(s_fw_titulo), "%s", cJSON_IsString(tit) ? tit->valuestring : "");
        snprintf(s_fw_checksum, sizeof(s_fw_checksum), "%s", cJSON_IsString(sum) ? sum->valuestring : "");
        s_fw_size = cJSON_IsNumber(tam) && tam->valuedouble > 0 ? (size_t)tam->valuedouble : 0;

        if (cJSON_IsString(alg) && strcasecmp(alg->valuestring, "SHA256") != 0) {
            // Con otro algoritmo no se puede comprobar el firmware
            s_fw_checksum[0] = '\0';
        }

        if (strcmp(s_fw_version, ota_version_actual()) == 0) {
            ESP_LOGI(TAG, "ThingsBoard tiene asignada la %s, que ya es la instalada", s_fw_version);
        } else {
            empezar_descarga();
        }
    }
    cJSON_Delete(raiz);
}

static void bloque_completo(void)
{
    s_chunk_pedido++;
    size_t hechos = ota_bytes_escritos();

    if (s_fw_size > 0) {
        int pct = (int)(hechos * 100 / s_fw_size);
        if (pct / 10 != s_ultimo_pct / 10) {
            s_ultimo_pct = pct;
            ESP_LOGI(TAG, "Descargando firmware: %d %% (%u / %u bytes)", pct, (unsigned)hechos,
                     (unsigned)s_fw_size);
        }
        if (hechos >= s_fw_size) {
            xTaskCreate(tarea_finalizar, "ota_fin", 4096, NULL, 5, NULL);
            esp_timer_stop(s_timer);
            return;
        }
    }
    pedir_bloque(s_chunk_pedido);
}

bool ota_tb_datos(esp_mqtt_event_handle_t ev)
{
    if (ev->current_data_offset > 0) {
        if (!s_en_bloque) return false;
        if (s_descargando && ota_escribir(ev->data, ev->data_len) != ESP_OK) {
            abortar("escritura");
        } else if (s_descargando && ev->current_data_offset + ev->data_len >= ev->total_data_len) {
            s_en_bloque = false;
            bloque_completo();
        }
        return true;
    }

    char topic[80];
    int n = ev->topic_len < (int)sizeof(topic) - 1 ? ev->topic_len : (int)sizeof(topic) - 1;
    memcpy(topic, ev->topic, n);
    topic[n] = '\0';
    s_en_bloque = false;

    if (strncmp(topic, "v2/fw/response/", 15) == 0) {
        int req = -1, bloque = -1;
        if (sscanf(topic, "v2/fw/response/%d/chunk/%d", &req, &bloque) != 2) return true;
        if (!s_descargando || req != s_req_id) return true;
        if (bloque != s_chunk_pedido) {
            ESP_LOGE(TAG, "Llegó el bloque %d y se esperaba el %d", bloque, s_chunk_pedido);
            abortar("bloque fuera de orden");
            return true;
        }
        if (ev->total_data_len == 0) {
            if (s_fw_size == 0 && ota_bytes_escritos() > 0) {
                xTaskCreate(tarea_finalizar, "ota_fin", 4096, NULL, 5, NULL);
                esp_timer_stop(s_timer);
            } else {
                abortar("bloque vacio");
            }
            return true;
        }
        if (ota_escribir(ev->data, ev->data_len) != ESP_OK) {
            abortar("escritura");
            return true;
        }
        if (ev->data_len >= ev->total_data_len) {
            bloque_completo();
        } else {
            s_en_bloque = true;
        }
        return true;
    }

    if (strncmp(topic, "v1/devices/me/attributes", 24) == 0) {
        if (ev->data_len == ev->total_data_len) procesar_atributos(ev->data, ev->data_len);
        return true;
    }

    if (strncmp(topic, "v1/devices/me/rpc/request/", 26) == 0) {
        if (ev->data_len != ev->total_data_len) return true;
        cJSON *j = cJSON_ParseWithLength(ev->data, ev->data_len);
        if (j != NULL) {
            const cJSON *m = cJSON_GetObjectItem(j, "method");
            bool ok = false;
            if (cJSON_IsString(m) && strcmp(m->valuestring, "ota_github") == 0) {
                ota_github_comprobar_ahora();
                ok = true;
            }
            char resp_topic[96];
            snprintf(resp_topic, sizeof(resp_topic), "v1/devices/me/rpc/response/%s", topic + 26);
            publicar(resp_topic, ok ? "{\"ok\":true}" : "{\"ok\":false}");
            cJSON_Delete(j);
        }
        return true;
    }
    return false;
}

void ota_tb_conectado(esp_mqtt_client_handle_t cliente)
{
    s_cli = cliente;
    if (s_timer == NULL) {
        const esp_timer_create_args_t args = {.callback = al_timeout, .name = "ota_tb_timeout"};
        ESP_ERROR_CHECK(esp_timer_create(&args, &s_timer));
    }

    esp_mqtt_client_subscribe(cliente, "v1/devices/me/attributes", 1);
    esp_mqtt_client_subscribe(cliente, "v1/devices/me/attributes/response/+", 1);
    esp_mqtt_client_subscribe(cliente, "v2/fw/response/+/chunk/+", 1);
    esp_mqtt_client_subscribe(cliente, "v1/devices/me/rpc/request/+", 1);

    char json[160];
    snprintf(json, sizeof(json), "{\"current_fw_title\":\"%s\",\"current_fw_version\":\"%s\"}",
             ota_nombre_proyecto(), ota_version_actual());
    telemetria(json);

    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        char prevista[32];
        size_t len = sizeof(prevista);
        if (nvs_get_str(h, NVS_CLAVE_VERSION, prevista, &len) == ESP_OK) {
            if (strcmp(prevista, ota_version_actual()) == 0) {
                estado_fw("UPDATED", NULL);
            } else {
                estado_fw("FAILED", "rollback");
                ESP_LOGE(TAG, "Se esperaba la %s pero corre la %s: el firmware nuevo no arrancó bien",
                         prevista, ota_version_actual());
            }
            nvs_erase_key(h, NVS_CLAVE_VERSION);
            nvs_commit(h);
        }
        nvs_close(h);
    }

    // Firmware asignado ahora mismo en ThingsBoard (por si se asignó mientras estaba apagada)
    publicar("v1/devices/me/attributes/request/1",
             "{\"sharedKeys\":\"fw_title,fw_version,fw_size,fw_checksum,fw_checksum_algorithm\"}");
}

void ota_tb_desconectado(void)
{
    if (s_descargando) {
        esp_timer_stop(s_timer);
        ota_cancelar();
        s_descargando = false;
        s_en_bloque = false;
        ESP_LOGW(TAG, "Conexión perdida durante la descarga: se reanudará al reconectar");
    }
}
