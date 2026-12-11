#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_mac.h"
#include "esp_http_server.h"
#include "lwip/sockets.h"
#include "wifi_sta.h"
#include "portal_wifi.h"

static const char *TAG = "portal";

extern const char portal_html_start[] asm("_binary_portal_html_start");

#define BIT_AP_ARRANCADO BIT0

static httpd_handle_t s_http;
static volatile bool s_dns_activo;
static TaskHandle_t s_dns_tarea;
static uint8_t s_ip_ap[4] = {192, 168, 4, 1};
static char s_url[32] = "http://192.168.4.1/";
static EventGroupHandle_t s_eventos;

static void url_decodificar(char *s)
{
    char *o = s;
    while (*s) {
        if (*s == '+') {
            *o++ = ' ';
            s++;
        } else if (*s == '%' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2])) {
            char h[3] = {s[1], s[2], 0};
            *o++ = (char)strtol(h, NULL, 16);
            s += 3;
        } else {
            *o++ = *s++;
        }
    }
    *o = '\0';
}

static int dns_respuesta(uint8_t *buf, int n, int cap, const uint8_t ip[4])
{
    if (n < 17 || (buf[2] & 0xF8) != 0) return 0;
    if (buf[4] != 0 || buf[5] != 1) return 0;

    int i = 12;
    while (i < n && buf[i] != 0) {
        if (buf[i] & 0xC0) return 0;
        i += buf[i] + 1;
    }
    int fin = i + 5;
    if (i >= n || fin > n) return 0;

    bool es_a = buf[i + 1] == 0 && buf[i + 2] == 1;
    int len = fin + (es_a ? 16 : 0);
    if (len > cap) return 0;

    buf[2] = 0x80 | (buf[2] & 0x01);
    buf[3] = 0x80;
    buf[6] = 0;
    buf[7] = es_a ? 1 : 0;
    buf[8] = buf[9] = buf[10] = buf[11] = 0;
    if (es_a) {
        uint8_t *r = buf + fin;
        r[0] = 0xC0; r[1] = 0x0C;
        r[2] = 0; r[3] = 1;
        r[4] = 0; r[5] = 1;
        r[6] = 0; r[7] = 0; r[8] = 0; r[9] = 60;
        r[10] = 0; r[11] = 4;
        memcpy(r + 12, ip, 4);
    }
    return len;
}

static void tarea_dns(void *arg)
{
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
    if (sock >= 0) {
        struct sockaddr_in dir = {0};
        dir.sin_family = AF_INET;
        dir.sin_port = htons(53);
        dir.sin_addr.s_addr = htonl(INADDR_ANY);
        struct timeval t = {.tv_sec = 1, .tv_usec = 0};
        setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof(t));

        if (bind(sock, (struct sockaddr *)&dir, sizeof(dir)) == 0) {
            uint8_t buf[256];
            while (s_dns_activo) {
                struct sockaddr_in cli;
                socklen_t cl = sizeof(cli);
                int n = recvfrom(sock, buf, sizeof(buf) - 16, 0, (struct sockaddr *)&cli, &cl);
                if (n <= 0) continue;
                int len = dns_respuesta(buf, n, sizeof(buf), s_ip_ap);
                if (len > 0) sendto(sock, buf, len, 0, (struct sockaddr *)&cli, cl);
            }
        } else {
            ESP_LOGE(TAG, "No se pudo abrir el puerto DNS");
        }
        close(sock);
    }
    s_dns_tarea = NULL;
    vTaskDelete(NULL);
}

static esp_err_t redirigir(httpd_req_t *req)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", s_url);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, "Redirigiendo...", HTTPD_RESP_USE_STRLEN);
}

static esp_err_t h_404(httpd_req_t *req, httpd_err_code_t err)
{
    return redirigir(req);
}

static esp_err_t h_raiz(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, portal_html_start, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t h_estado(httpd_req_t *req)
{
    const char *error = wifi_sta_ultimo_error();
    const char *estado = wifi_sta_probando() ? "probando"
                       : wifi_sta_conectado() ? "conectado"
                       : error[0] ? "error" : "portal";
    char json[200];
    snprintf(json, sizeof(json), "{\"estado\":\"%s\",\"error\":\"%s\"}", estado, error);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t responder_json(httpd_req_t *req, const char *estado, const char *json)
{
    httpd_resp_set_status(req, estado);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t h_guardar(httpd_req_t *req)
{
    char cuerpo[400];
    if (req->content_len == 0 || req->content_len >= sizeof(cuerpo)) {
        return responder_json(req, "400 Bad Request", "{\"ok\":false,\"error\":\"Datos no válidos\"}");
    }
    size_t total = 0;
    while (total < req->content_len) {
        int r = httpd_req_recv(req, cuerpo + total, req->content_len - total);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (r <= 0) return ESP_FAIL;
        total += r;
    }
    cuerpo[total] = '\0';

    char ssid[100], clave[200];
    if (httpd_query_key_value(cuerpo, "ssid", ssid, sizeof(ssid)) != ESP_OK) ssid[0] = '\0';
    if (httpd_query_key_value(cuerpo, "clave", clave, sizeof(clave)) != ESP_OK) clave[0] = '\0';
    url_decodificar(ssid);
    url_decodificar(clave);

    size_t ls = strlen(ssid), lc = strlen(clave);
    if (ls < 1 || ls > 32) {
        return responder_json(req, "400 Bad Request", "{\"ok\":false,\"error\":\"El nombre de la red debe tener entre 1 y 32 caracteres\"}");
    }
    if (lc != 0 && (lc < 8 || lc > 63)) {
        return responder_json(req, "400 Bad Request", "{\"ok\":false,\"error\":\"La contraseña debe tener entre 8 y 63 caracteres\"}");
    }

    ESP_LOGI(TAG, "Probando la red '%s'...", ssid);
    if (!wifi_sta_probar(ssid, clave)) {
        return responder_json(req, "409 Conflict", "{\"ok\":false,\"error\":\"Ya se está probando otra red, espera unos segundos\"}");
    }
    return responder_json(req, "200 OK", "{\"ok\":true}");
}

static void iniciar_http(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 6144;
    cfg.max_open_sockets = 4;
    cfg.max_uri_handlers = 8;
    cfg.lru_purge_enable = true;
    cfg.uri_match_fn = httpd_uri_match_wildcard;

    if (httpd_start(&s_http, &cfg) != ESP_OK) {
        ESP_LOGE(TAG, "No se pudo arrancar el servidor web");
        s_http = NULL;
        return;
    }
    // El orden importa: la última ("/*") recoge todo lo demás y redirige a la página
    const httpd_uri_t uris[] = {
        {.uri = "/",        .method = HTTP_GET,  .handler = h_raiz},
        {.uri = "/estado",  .method = HTTP_GET,  .handler = h_estado},
        {.uri = "/guardar", .method = HTTP_POST, .handler = h_guardar},
        {.uri = "/*",       .method = HTTP_GET,  .handler = redirigir},
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        httpd_register_uri_handler(s_http, &uris[i]);
    }
    httpd_register_err_handler(s_http, HTTPD_404_NOT_FOUND, h_404);
}

static void al_ap_arrancado(void *arg, esp_event_base_t base, int32_t id, void *datos)
{
    xEventGroupSetBits(s_eventos, BIT_AP_ARRANCADO);
}

void portal_iniciar(void)
{
    if (s_http != NULL) return;
    if (s_eventos == NULL) s_eventos = xEventGroupCreate();

    // Punto de acceso: "Riego-Central-XXXX", con los 2 últimos bytes de la MAC de fábrica
    wifi_config_t ap = {0};
    uint8_t mac[6];
    esp_efuse_mac_get_default(mac);
    int n = snprintf((char *)ap.ap.ssid, sizeof(ap.ap.ssid), "Riego-Central-%02X%02X", mac[4], mac[5]);
    ap.ap.ssid_len = (uint8_t)n;
    ap.ap.channel = CONFIG_PORTAL_AP_CANAL;
    ap.ap.max_connection = 4;
    const char *clave_ap = CONFIG_PORTAL_AP_CLAVE;
    size_t lc = strlen(clave_ap);
    if (lc >= 8 && lc <= 63) {
        strlcpy((char *)ap.ap.password, clave_ap, sizeof(ap.ap.password));
        ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    } else {
        ap.ap.authmode = WIFI_AUTH_OPEN;
        ESP_LOGW(TAG, "La clave del portal tiene menos de 8 caracteres: el punto de acceso queda ABIERTO");
    }

    xEventGroupClearBits(s_eventos, BIT_AP_ARRANCADO);
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_AP_START, al_ap_arrancado, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
    xEventGroupWaitBits(s_eventos, BIT_AP_ARRANCADO, pdFALSE, pdTRUE, pdMS_TO_TICKS(5000));
    esp_event_handler_unregister(WIFI_EVENT, WIFI_EVENT_AP_START, al_ap_arrancado);
    vTaskDelay(pdMS_TO_TICKS(300));

    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    if (netif != NULL) {
        esp_netif_ip_info_t ip;
        esp_netif_get_ip_info(netif, &ip);
        memcpy(s_ip_ap, &ip.ip.addr, 4);
        char txt[16];
        esp_ip4addr_ntoa(&ip.ip, txt, sizeof(txt));
        snprintf(s_url, sizeof(s_url), "http://%s/", txt);

        esp_netif_dns_info_t dns = {0};
        dns.ip.u_addr.ip4 = ip.ip;
        dns.ip.type = ESP_IPADDR_TYPE_V4;
        uint8_t ofrecer_dns = 1;
        esp_netif_dhcps_stop(netif);
        esp_netif_dhcps_option(netif, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER,
                               &ofrecer_dns, sizeof(ofrecer_dns));
        esp_netif_set_dns_info(netif, ESP_NETIF_DNS_MAIN, &dns);
        esp_netif_dhcps_start(netif);
    }

    s_dns_activo = true;
    xTaskCreate(tarea_dns, "portal_dns", 3072, NULL, 4, &s_dns_tarea);
    iniciar_http();

    ESP_LOGW(TAG, "PORTAL ABIERTO: conéctate a la red WiFi '%s' y abre %s", (char *)ap.ap.ssid, s_url);
}

void portal_detener(void)
{
    if (s_http == NULL) return;
    httpd_stop(s_http);
    s_http = NULL;

    s_dns_activo = false;
    for (int i = 0; i < 30 && s_dns_tarea != NULL; i++) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    esp_wifi_set_mode(WIFI_MODE_STA);
    ESP_LOGI(TAG, "Portal cerrado");
}
