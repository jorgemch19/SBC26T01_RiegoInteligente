#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "nvs.h"
#include "driver/gpio.h"
#include "wifi_sta.h"
#include "portal_wifi.h"
#include "protocolo.h"

static const char *TAG = "wifi_sta";

#define WIFI_CONECTADO  BIT0
#define NVS_ESPACIO     "wifi"
#define REINTENTO_PORTAL_MS 60000
#define CIERRE_TRAS_MS  6000

static EventGroupHandle_t s_wifi_eventos;
static const uint8_t s_mac_central[6] = MAC_CENTRAL_INIT;

static char s_ssid[33], s_clave[64];
static char s_cand_ssid[33], s_cand_clave[64];
static char s_error[96];

static volatile bool s_conectado;
static volatile bool s_probando;
static volatile bool s_alguna_vez;
static volatile bool s_pedir_portal;
static bool s_forzar_portal;
static volatile bool s_portal_abierto;
static volatile int  s_fallos;
static volatile int  s_fallos_prueba;
static volatile TickType_t s_cerrar_en;

static void cargar_credenciales(void)
{
    s_ssid[0] = s_clave[0] = '\0';
    nvs_handle_t h;
    if (nvs_open(NVS_ESPACIO, NVS_READONLY, &h) == ESP_OK) {
        size_t ls = sizeof(s_ssid), lc = sizeof(s_clave);
        if (nvs_get_str(h, "ssid", s_ssid, &ls) != ESP_OK) s_ssid[0] = '\0';
        if (nvs_get_str(h, "clave", s_clave, &lc) != ESP_OK) s_clave[0] = '\0';
        nvs_close(h);
    }
    if (s_ssid[0] != '\0') {
        ESP_LOGI(TAG, "Usando la red guardada desde el portal: '%s'", s_ssid);
        return;
    }
    strncpy(s_ssid, CONFIG_WIFI_SSID, sizeof(s_ssid) - 1);
    strncpy(s_clave, CONFIG_WIFI_PASSWORD, sizeof(s_clave) - 1);
}

static void guardar_credenciales(const char *ssid, const char *clave)
{
    nvs_handle_t h;
    if (nvs_open(NVS_ESPACIO, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, "ssid", ssid);
        nvs_set_str(h, "clave", clave);
        nvs_commit(h);
        nvs_close(h);
        ESP_LOGI(TAG, "Red '%s' guardada", ssid);
    } else {
        ESP_LOGE(TAG, "No se pudo guardar la red en NVS");
    }
}

static void aplicar_config(const char *ssid, const char *clave)
{
    wifi_config_t wc = {0};
    strncpy((char *)wc.sta.ssid, ssid, sizeof(wc.sta.ssid) - 1);
    strncpy((char *)wc.sta.password, clave, sizeof(wc.sta.password) - 1);
    wc.sta.threshold.authmode = clave[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    esp_wifi_set_config(WIFI_IF_STA, &wc);
}

static void manejador_wifi(void *arg, esp_event_base_t base, int32_t id, void *datos)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (s_ssid[0] != '\0' && !s_forzar_portal) esp_wifi_connect();

    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *d = (wifi_event_sta_disconnected_t *)datos;
        s_conectado = false;
        xEventGroupClearBits(s_wifi_eventos, WIFI_CONECTADO);
        if (d->reason == WIFI_REASON_ASSOC_LEAVE) return;

        if (s_probando) {
            if (++s_fallos_prueba >= 2) {
                s_probando = false;
                strcpy(s_error, "No se pudo conectar. Revisa el nombre y la contraseña.");
                ESP_LOGW(TAG, "La red '%s' no ha funcionado (motivo %d)", s_cand_ssid, d->reason);
            } else {
                esp_wifi_connect();
            }
        } else if (s_portal_abierto) {
            // Con el portal abierto no se reintenta aquí: cambiar de canal echaría al móvil
            // del punto de acceso. Lo hace el vigilante cada REINTENTO_PORTAL_MS si no hay nadie.
        } else {
            ESP_LOGW(TAG, "WiFi desconectado (motivo %d), reintentando...", d->reason);
            if (!s_alguna_vez && ++s_fallos >= CONFIG_WIFI_INTENTOS_PORTAL) s_pedir_portal = true;
            esp_wifi_connect();
        }

    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ev = (ip_event_got_ip_t *)datos;
        ESP_LOGI(TAG, "IP obtenida: " IPSTR, IP2STR(&ev->ip_info.ip));
        s_conectado = true;
        s_alguna_vez = true;
        s_fallos = 0;
        s_pedir_portal = false;
        if (s_probando) {
            strcpy(s_ssid, s_cand_ssid);
            strcpy(s_clave, s_cand_clave);
            guardar_credenciales(s_ssid, s_clave);
            s_probando = false;
            s_error[0] = '\0';
        }
        if (s_portal_abierto) s_cerrar_en = xTaskGetTickCount() + pdMS_TO_TICKS(CIERRE_TRAS_MS);
        xEventGroupSetBits(s_wifi_eventos, WIFI_CONECTADO);
    }
}

static void tarea_vigilante(void *arg)
{
    TickType_t ultimo_intento = xTaskGetTickCount();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(500));
        TickType_t ahora = xTaskGetTickCount();

        if (s_pedir_portal && !s_portal_abierto && !s_conectado) {
            s_portal_abierto = true;
            s_pedir_portal = false;
            ESP_LOGW(TAG, "Sin WiFi: se abre el portal de configuración");
            esp_wifi_disconnect();
            portal_iniciar();
            ultimo_intento = ahora;
        }

        if (s_portal_abierto) {
            if (s_cerrar_en != 0 && (int32_t)(ahora - s_cerrar_en) >= 0) {
                s_cerrar_en = 0;
                portal_detener();
                s_portal_abierto = false;
            } else if (!s_probando && !s_conectado && s_ssid[0] != '\0' &&
                       (ahora - ultimo_intento) >= pdMS_TO_TICKS(REINTENTO_PORTAL_MS)) {
                ultimo_intento = ahora;
                wifi_sta_list_t lista;
                if (esp_wifi_ap_get_sta_list(&lista) == ESP_OK && lista.num == 0) {
                    ESP_LOGI(TAG, "Portal sin uso: se reintenta la red '%s'", s_ssid);
                    aplicar_config(s_ssid, s_clave);
                    esp_wifi_connect();
                }
            }
        }
    }
}

bool wifi_sta_probar(const char *ssid, const char *clave)
{
    if (s_probando) return false;
    strncpy(s_cand_ssid, ssid, sizeof(s_cand_ssid) - 1);
    s_cand_ssid[sizeof(s_cand_ssid) - 1] = '\0';
    strncpy(s_cand_clave, clave, sizeof(s_cand_clave) - 1);
    s_cand_clave[sizeof(s_cand_clave) - 1] = '\0';
    s_error[0] = '\0';
    s_fallos_prueba = 0;
    s_cerrar_en = 0;
    s_probando = true;
    esp_wifi_disconnect();
    aplicar_config(s_cand_ssid, s_cand_clave);
    esp_wifi_connect();
    return true;
}

bool wifi_sta_probando(void) { return s_probando; }
bool wifi_sta_conectado(void) { return s_conectado; }
const char *wifi_sta_ultimo_error(void) { return s_error; }

static bool boton_portal_pulsado(void)
{
#if CONFIG_PORTAL_BOTON_GPIO >= 0
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << CONFIG_PORTAL_BOTON_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&cfg);
    vTaskDelay(pdMS_TO_TICKS(20));
    for (int ms = 0; ms < CONFIG_PORTAL_BOTON_MS; ms += 50) {
        if (gpio_get_level(CONFIG_PORTAL_BOTON_GPIO) != 0) return false;
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    return true;
#else
    return false;
#endif
}

void wifi_sta_conectar(void)
{
    s_wifi_eventos = xEventGroupCreate();
    cargar_credenciales();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, manejador_wifi, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, manejador_wifi, NULL));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    aplicar_config(s_ssid, s_clave);

    // MAC fija de la centralita (la que conocen los esclavos) y modo largo alcance
    ESP_ERROR_CHECK(esp_wifi_set_mac(WIFI_IF_STA, s_mac_central));
    ESP_ERROR_CHECK(esp_wifi_set_protocol(WIFI_IF_STA,
        WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N | WIFI_PROTOCOL_LR));

    s_forzar_portal = boton_portal_pulsado();
    if (s_forzar_portal) ESP_LOGW(TAG, "Botón pulsado en el arranque: se abrirá el portal");
    s_pedir_portal = s_forzar_portal || (s_ssid[0] == '\0');
    xTaskCreate(tarea_vigilante, "wifi_vigilante", 4096, NULL, 3, NULL);

    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_NONE);

    xEventGroupWaitBits(s_wifi_eventos, WIFI_CONECTADO, pdFALSE, pdTRUE, portMAX_DELAY);
}
