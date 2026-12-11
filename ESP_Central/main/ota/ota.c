// ota.c - Escritor de firmware común (A/B + SHA-256 + rollback). Ver ota.h.
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "mbedtls/sha256.h"
#include "valvula.h"
#include "tb_gateway.h"
#include "ota.h"
#include "ota_github.h"

static const char *TAG = "ota";

static SemaphoreHandle_t s_mutex;
static bool s_en_curso = false;
static bool s_reinicio_pendiente = false;
static ota_origen_t s_origen;
static esp_ota_handle_t s_handle;
static const esp_partition_t *s_part;
static size_t s_total;
static size_t s_escritos;
static mbedtls_sha256_context s_sha;

const char *ota_version_actual(void)
{
    return esp_app_get_description()->version;
}

const char *ota_nombre_proyecto(void)
{
    return esp_app_get_description()->project_name;
}

int ota_comparar_versiones(const char *a, const char *b)
{
    int va[3] = {0, 0, 0}, vb[3] = {0, 0, 0};
    if (*a == 'v' || *a == 'V') a++;
    if (*b == 'v' || *b == 'V') b++;
    sscanf(a, "%d.%d.%d", &va[0], &va[1], &va[2]);
    sscanf(b, "%d.%d.%d", &vb[0], &vb[1], &vb[2]);
    for (int i = 0; i < 3; i++) {
        if (va[i] != vb[i]) return va[i] > vb[i] ? 1 : -1;
    }
    return 0;
}

bool ota_en_curso(void)
{
    return s_en_curso;
}

size_t ota_bytes_escritos(void)
{
    return s_escritos;
}

bool ota_empezar(ota_origen_t origen, size_t tamano)
{
    bool ok = false;
    esp_err_t r;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (s_en_curso) {
        ESP_LOGW(TAG, "Ya hay una actualización en curso");
        goto fin;
    }
    s_part = esp_ota_get_next_update_partition(NULL);
    if (s_part == NULL) {
        ESP_LOGE(TAG, "No hay ranura OTA libre: ¿tabla de particiones con ota_0 y ota_1?");
        goto fin;
    }
    if (tamano > s_part->size) {
        ESP_LOGE(TAG, "El firmware (%u bytes) no cabe en la ranura '%s' (%u bytes)",
                 (unsigned)tamano, s_part->label, (unsigned)s_part->size);
        goto fin;
    }
    r = esp_ota_begin(s_part, tamano ? tamano : OTA_SIZE_UNKNOWN, &s_handle);
    if (r != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin: %s", esp_err_to_name(r));
        goto fin;
    }
    mbedtls_sha256_init(&s_sha);
    mbedtls_sha256_starts(&s_sha, 0);
    s_total = tamano;
    s_escritos = 0;
    s_origen = origen;
    s_en_curso = true;
    ok = true;
    ESP_LOGI(TAG, "OTA desde %s: se escribirá en la ranura '%s' (%u bytes)",
             origen == OTA_ORIGEN_GITHUB ? "GitHub" : "ThingsBoard", s_part->label, (unsigned)tamano);
fin:
    xSemaphoreGive(s_mutex);
    return ok;
}

// Libera el escritor (con el mutex cogido). abortar = true cuando no se llegó a esp_ota_end()
static void liberar(bool abortar)
{
    if (abortar) esp_ota_abort(s_handle);
    mbedtls_sha256_free(&s_sha);
    s_en_curso = false;
}

esp_err_t ota_escribir(const void *datos, size_t len)
{
    esp_err_t r = ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (!s_en_curso || s_reinicio_pendiente) goto fin;
    if (s_total && s_escritos + len > s_total) {
        ESP_LOGE(TAG, "Llegan más bytes de los anunciados");
        liberar(true);
        r = ESP_ERR_INVALID_SIZE;
        goto fin;
    }
    r = esp_ota_write(s_handle, datos, len);
    if (r != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_write: %s", esp_err_to_name(r));
        liberar(true);
        goto fin;
    }
    mbedtls_sha256_update(&s_sha, datos, len);
    s_escritos += len;
fin:
    xSemaphoreGive(s_mutex);
    return r;
}

static void sha_a_hex(const uint8_t h[32], char out[65])
{
    for (int i = 0; i < 32; i++) sprintf(out + 2 * i, "%02x", h[i]);
}

esp_err_t ota_terminar(const char *sha256_hex)
{
    esp_err_t r = ESP_ERR_INVALID_STATE;
    uint8_t hash[32];
    char hex[65];
    esp_app_desc_t nuevo;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (!s_en_curso || s_reinicio_pendiente) goto fin;

    if (s_total && s_escritos != s_total) {
        ESP_LOGE(TAG, "Firmware incompleto: %u de %u bytes", (unsigned)s_escritos, (unsigned)s_total);
        liberar(true);
        r = ESP_ERR_INVALID_SIZE;
        goto fin;
    }

    // 1) SHA-256 de lo recibido contra el anunciado
    mbedtls_sha256_finish(&s_sha, hash);
    sha_a_hex(hash, hex);
    if (sha256_hex != NULL && strlen(sha256_hex) == 64) {
        if (strcasecmp(hex, sha256_hex) != 0) {
            ESP_LOGE(TAG, "SHA-256 distinto. Recibido %s, esperado %s", hex, sha256_hex);
            liberar(true);
            r = ESP_ERR_INVALID_CRC;
            goto fin;
        }
        ESP_LOGI(TAG, "SHA-256 correcto");
    } else {
        ESP_LOGW(TAG, "Sin SHA-256 con el que comparar (recibido %s)", hex);
    }

    r = esp_ota_end(s_handle);
    if (r != ESP_OK) {
        ESP_LOGE(TAG, "Imagen no válida (esp_ota_end: %s)", esp_err_to_name(r));
        liberar(false);
        goto fin;
    }

    // 3) Mismo proyecto: evita instalar por error el firmware de otro dispositivo
    r = esp_ota_get_partition_description(s_part, &nuevo);
    if (r != ESP_OK || strncmp(nuevo.project_name, ota_nombre_proyecto(), sizeof(nuevo.project_name)) != 0) {
        ESP_LOGE(TAG, "El firmware es del proyecto '%s' y este es '%s': se descarta",
                 r == ESP_OK ? nuevo.project_name : "?", ota_nombre_proyecto());
        liberar(false);
        r = ESP_ERR_INVALID_VERSION;
        goto fin;
    }

    r = esp_ota_set_boot_partition(s_part);
    if (r != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition: %s", esp_err_to_name(r));
        liberar(false);
        goto fin;
    }
    mbedtls_sha256_free(&s_sha);
    s_reinicio_pendiente = true;
    ESP_LOGI(TAG, "Firmware %s verificado en '%s'", nuevo.version, s_part->label);
fin:
    xSemaphoreGive(s_mutex);
    return r;
}

void ota_cancelar(void)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (s_en_curso && !s_reinicio_pendiente) {
        liberar(true);
        ESP_LOGW(TAG, "Actualización cancelada");
    }
    xSemaphoreGive(s_mutex);
}

static bool hay_valvula_abierta(void)
{
    for (int z = 0; z < NUM_VALVULAS; z++) {
        if (valvula_abierta(z)) return true;
    }
    return false;
}

static void tarea_reiniciar(void *arg)
{
    for (int s = 0; s < CONFIG_OTA_ESPERA_VALVULAS_S && hay_valvula_abierta(); s++) {
        if (s == 0) ESP_LOGI(TAG, "Hay una válvula abierta: espero a que termine el riego para reiniciar");
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    ESP_LOGW(TAG, "Reiniciando con el firmware nuevo");
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
}

void ota_reiniciar_cuando_seguro(void)
{
    xTaskCreate(tarea_reiniciar, "ota_reinicio", 3072, NULL, 5, NULL);
}

// ---------------- Rollback ----------------
static void tarea_validacion(void *arg)
{
    ESP_LOGW(TAG, "Firmware %s en prueba: tiene %d s para conectar con ThingsBoard",
             ota_version_actual(), CONFIG_OTA_VALIDACION_S);
    for (int s = 0; s < CONFIG_OTA_VALIDACION_S; s++) {
        if (tb_conectado()) {
            ESP_ERROR_CHECK(esp_ota_mark_app_valid_cancel_rollback());
            ESP_LOGI(TAG, "Firmware %s validado", ota_version_actual());
            vTaskDelete(NULL);
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    ESP_LOGE(TAG, "No se ha conectado a ThingsBoard: vuelvo al firmware anterior");
    esp_ota_mark_app_invalid_rollback_and_reboot();
    vTaskDelete(NULL);
}

void ota_iniciar(void)
{
    s_mutex = xSemaphoreCreateMutex();

    const esp_partition_t *ejecutando = esp_ota_get_running_partition();
    esp_ota_img_states_t estado;
    ESP_LOGI(TAG, "Firmware %s (proyecto %s) en la ranura '%s'",
             ota_version_actual(), ota_nombre_proyecto(), ejecutando->label);

    if (esp_ota_get_state_partition(ejecutando, &estado) == ESP_OK &&
        estado == ESP_OTA_IMG_PENDING_VERIFY) {
        xTaskCreate(tarea_validacion, "ota_validar", 3072, NULL, 5, NULL);
    }

    ota_github_iniciar();
}
