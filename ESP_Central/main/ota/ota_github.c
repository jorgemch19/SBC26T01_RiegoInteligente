#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"
#include "hora.h"
#include "tb_gateway.h"
#include "ota.h"
#include "ota_github.h"

static const char *TAG = "ota_github";

#define ARCHIVO_MANIFIESTO  "central.json"
#define MANIFIESTO_MAX      1024
#define REINTENTOS_DESCARGA 10   // si se corta, se sigue desde el último byte recibido

static TaskHandle_t s_tarea;
static char s_version_fallida[32];

typedef struct {
    bool a_ota;
    char *buf;
    size_t len;
    size_t cap;
    esp_err_t err;
    int estado_ok;   // 200 = archivo entero, 206 = trozo pedido con Range
} descarga_t;

static esp_err_t evento_http(esp_http_client_event_t *evt)
{
    descarga_t *d = evt->user_data;
    if (evt->event_id != HTTP_EVENT_ON_DATA || d->err != ESP_OK ||
        esp_http_client_get_status_code(evt->client) != d->estado_ok) {
        return ESP_OK;
    }
    if (d->a_ota) {
        d->err = ota_escribir(evt->data, evt->data_len);
    } else if (d->len + evt->data_len < d->cap) {
        memcpy(d->buf + d->len, evt->data, evt->data_len);
        d->len += evt->data_len;
        d->buf[d->len] = '\0';
    } else {
        d->err = ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

// Descarga 'archivo' desde el byte 'desde' (0 = desde el principio)
static esp_err_t descargar(const char *archivo, descarga_t *d, size_t desde)
{
    char url[320];
    size_t n = strlen(CONFIG_OTA_GITHUB_URL_BASE);
    snprintf(url, sizeof(url), "%s%s%s", CONFIG_OTA_GITHUB_URL_BASE,
             (n && CONFIG_OTA_GITHUB_URL_BASE[n - 1] == '/') ? "" : "/", archivo);

    esp_http_client_config_t cfg = {
        .url = url,
        .event_handler = evento_http,
        .user_data = d,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 60000,
        .buffer_size = 4096,
        .buffer_size_tx = 1024,
        .max_redirection_count = 5,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (cli == NULL) return ESP_FAIL;

    if (strlen(CONFIG_OTA_GITHUB_TOKEN) > 0) {
        char cab[200];
        snprintf(cab, sizeof(cab), "token %s", CONFIG_OTA_GITHUB_TOKEN);
        esp_http_client_set_header(cli, "Authorization", cab);
    }

    // Para reanudar: se pide solo lo que falta y el servidor contesta 206
    d->estado_ok = 200;
    if (desde > 0) {
        char rango[40];
        snprintf(rango, sizeof(rango), "bytes=%u-", (unsigned)desde);
        esp_http_client_set_header(cli, "Range", rango);
        d->estado_ok = 206;
    }

    esp_err_t r = esp_http_client_perform(cli);
    int estado = esp_http_client_get_status_code(cli);
    esp_http_client_cleanup(cli);

    if (r == ESP_OK && estado != d->estado_ok) {
        ESP_LOGW(TAG, "%s: HTTP %d", archivo, estado);
        return ESP_ERR_NOT_FOUND;
    }
    return r == ESP_OK ? d->err : r;
}

// Descarga el firmware a la ranura OTA. Si la conexión se corta, vuelve a
// pedir el archivo desde el último byte escrito (cabecera Range).
static esp_err_t descargar_firmware(const char *archivo, size_t tamano)
{
    for (int intento = 1; ; intento++) {
        descarga_t d = {.a_ota = true, .err = ESP_OK};
        esp_err_t r = descargar(archivo, &d, ota_bytes_escritos());
        if (d.err != ESP_OK) return d.err;              // fallo al escribir en flash: no se reintenta
        if (ota_bytes_escritos() >= tamano) return ESP_OK;
        if (r == ESP_ERR_NOT_FOUND || intento > REINTENTOS_DESCARGA) {
            return r == ESP_OK ? ESP_ERR_INVALID_SIZE : r;
        }
        ESP_LOGW(TAG, "Descarga cortada en %u de %u bytes (%s). Reintento %d de %d desde ahí",
                 (unsigned)ota_bytes_escritos(), (unsigned)tamano, esp_err_to_name(r),
                 intento, REINTENTOS_DESCARGA);
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
}

static bool es_sha256_hex(const char *s)
{
    if (s == NULL || strlen(s) != 64) return false;
    for (int i = 0; i < 64; i++) {
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f') ||
              (s[i] >= 'A' && s[i] <= 'F'))) return false;
    }
    return true;
}

static void comprobar(void)
{
    if (!hora_sincronizada()) {
        ESP_LOGW(TAG, "Aún sin hora (SNTP): no se puede comprobar GitHub");
        return;
    }
    if (ota_en_curso()) return;

    char buf[MANIFIESTO_MAX];
    descarga_t m = {.a_ota = false, .buf = buf, .cap = sizeof(buf), .err = ESP_OK};
    buf[0] = '\0';
    esp_err_t r = descargar(ARCHIVO_MANIFIESTO, &m, 0);
    if (r != ESP_OK) {
        ESP_LOGW(TAG, "No se pudo leer %s: %s", ARCHIVO_MANIFIESTO, esp_err_to_name(r));
        return;
    }
    cJSON *j = cJSON_Parse(buf);
    if (j == NULL) {
        ESP_LOGW(TAG, "%s no es un JSON válido", ARCHIVO_MANIFIESTO);
        return;
    }
    const cJSON *jv = cJSON_GetObjectItem(j, "version");
    const cJSON *ja = cJSON_GetObjectItem(j, "archivo");
    const cJSON *jh = cJSON_GetObjectItem(j, "sha256");
    const cJSON *js = cJSON_GetObjectItem(j, "size");

    char version[32] = "", archivo[96] = "central.bin", sha[65] = "";
    size_t tamano = cJSON_IsNumber(js) && js->valuedouble > 0 ? (size_t)js->valuedouble : 0;
    if (cJSON_IsString(jv)) snprintf(version, sizeof(version), "%s", jv->valuestring);
    if (cJSON_IsString(ja)) snprintf(archivo, sizeof(archivo), "%s", ja->valuestring);
    if (cJSON_IsString(jh)) snprintf(sha, sizeof(sha), "%s", jh->valuestring);
    cJSON_Delete(j);

    if (version[0] == '\0' || !es_sha256_hex(sha) || tamano == 0 ||
        strstr(archivo, "..") != NULL || archivo[0] == '/') {
        ESP_LOGE(TAG, "Manifiesto incompleto: hacen falta version, sha256 (64 hex) y size");
        return;
    }

    int cmp = ota_comparar_versiones(version, ota_version_actual());
    if (cmp <= 0) {
        ESP_LOGI(TAG, "GitHub tiene la %s y esta centralita ya tiene la %s: al día", version,
                 ota_version_actual());
        return;
    }
    if (strcmp(version, s_version_fallida) == 0) {
        ESP_LOGW(TAG, "La %s ya falló antes: no se reintenta hasta reiniciar", version);
        return;
    }

    ESP_LOGW(TAG, "Firmware nuevo en GitHub: %s (actual %s). Descargando...", version,
             ota_version_actual());
    char estado[64];
    snprintf(estado, sizeof(estado), "actualizando a %s", version);
    tb_enviar_estado_centralita(estado);

    if (!ota_empezar(OTA_ORIGEN_GITHUB, tamano)) return;
    r = descargar_firmware(archivo, tamano);
    if (r == ESP_OK) r = ota_terminar(sha);
    if (r != ESP_OK) {
        ota_cancelar();
        snprintf(s_version_fallida, sizeof(s_version_fallida), "%s", version);
        ESP_LOGE(TAG, "Actualización a %s fallida: %s", version, esp_err_to_name(r));
        tb_enviar_estado_centralita("fallo al actualizar el firmware");
        return;
    }
    ota_reiniciar_cuando_seguro();
}

static void tarea_github(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(120 * 1000));
    while (1) {
        comprobar();
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS((uint32_t)CONFIG_OTA_GITHUB_INTERVALO_MIN * 60 * 1000));
    }
}

void ota_github_comprobar_ahora(void)
{
    if (s_tarea != NULL) xTaskNotifyGive(s_tarea);
}

void ota_github_iniciar(void)
{
    if (strlen(CONFIG_OTA_GITHUB_URL_BASE) == 0) {
        ESP_LOGI(TAG, "GitHub desactivado (CONFIG_OTA_GITHUB_URL_BASE vacío)");
        return;
    }
    ESP_LOGI(TAG, "Se buscará firmware nuevo en GitHub cada %d min", CONFIG_OTA_GITHUB_INTERVALO_MIN);
    xTaskCreate(tarea_github, "ota_github", 10240, NULL, 4, &s_tarea);
}
