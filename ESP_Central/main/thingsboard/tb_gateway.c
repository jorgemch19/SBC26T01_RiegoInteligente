// Comunicación con ThingsBoard por MQTT (API de gateway).
// Aquí solo se montan y se leen los mensajes; la lógica de riego está en riego.c.
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "esp_log.h"
#include "mqtt_client.h"
#include "cJSON.h"
#include "zonas.h"
#include "riego.h"
#include "valvula.h"
#include "tb_gateway.h"
#include "ota_tb.h"

static const char *TAG = "centralita";

static esp_mqtt_client_handle_t s_mqtt;
static volatile bool s_mqtt_conectado = false;   // para no publicar si no hay conexión

// Pide a ThingsBoard el valor actual del atributo compartido "habilitada" de una zona.
// La respuesta llega por v1/gateway/attributes/response (ver procesar_respuesta_atributo).
// El "id" de la petición es el índice de la zona: así sabemos de quién es la respuesta.
static void pedir_habilitada(int zona)
{
    char json[96];
    snprintf(json, sizeof(json), "{\"id\":%d,\"device\":\"%s\",\"client\":false,\"key\":\"habilitada\"}",
             zona, zonas_nombre(zona));
    esp_mqtt_client_publish(s_mqtt, "v1/gateway/attributes/request", json, 0, 1, 0);
}

// Avisa a ThingsBoard de que una zona está conectada a través de la centralita.
// Si el dispositivo no existe, ThingsBoard lo crea solo con el perfil "zona".
// Después pide "habilitada", por si ha cambiado mientras no había conexión.
static void alta_zona(int zona)
{
    if (!s_mqtt_conectado) return;   // se hará al (re)conectar
    char json[64];
    snprintf(json, sizeof(json), "{\"device\":\"%s\",\"type\":\"zona\"}", zonas_nombre(zona));
    esp_mqtt_client_publish(s_mqtt, "v1/gateway/connect", json, 0, 1, 0);
    ESP_LOGI(TAG, "Alta de zona -> %s", json);
    pedir_habilitada(zona);
}

// Da de alta todas las zonas conocidas (en cada conexión con ThingsBoard)
static void zonas_dar_de_alta(void)
{
    for (int i = 0; i < MAX_ZONAS; i++) {
        if (zonas_conocida(i)) alta_zona(i);
    }
}

bool tb_conectado(void)
{
    return s_mqtt_conectado;
}

void tb_enviar_zona(int zona, float temperatura, float humedad_suelo)
{
    // Primera vez que llegan datos de esta zona: se apunta y se da de alta.
    // El alta va ANTES que la telemetría para que ThingsBoard use el perfil "zona".
    if (zonas_registrar(zona)) {
        alta_zona(zona);
    }
    if (!s_mqtt_conectado) return;
    // Si un sensor ha fallado llega NAN: esa medida no se envía (NAN no es JSON válido)
    char medidas[80];
    int n = 0;
    if (!isnan(temperatura)) {
        n += snprintf(medidas + n, sizeof(medidas) - n, "\"temperatura\":%.1f", temperatura);
    }
    if (!isnan(humedad_suelo)) {
        n += snprintf(medidas + n, sizeof(medidas) - n, "%s\"humedad_suelo\":%.1f",
                      n ? "," : "", humedad_suelo);
    }
    if (n == 0) return;
    char json[128];
    snprintf(json, sizeof(json), "{\"%s\":[{%s}]}", zonas_nombre(zona), medidas);
    esp_mqtt_client_publish(s_mqtt, "v1/gateway/telemetry", json, 0, 1, 0);
    ESP_LOGI(TAG, "Telemetría -> %s", json);
}

void tb_enviar_centralita(bool lluvia, bool valvula1, bool valvula2)
{
    if (!s_mqtt_conectado) return;
    char json[96];
    snprintf(json, sizeof(json), "{\"lluvia\":%s,\"valvula_1\":%s,\"valvula_2\":%s}",
             lluvia ? "true" : "false",
             valvula1 ? "true" : "false",
             valvula2 ? "true" : "false");
    esp_mqtt_client_publish(s_mqtt, "v1/devices/me/telemetry", json, 0, 1, 0);
    ESP_LOGI(TAG, "Centralita -> %s", json);
}

void tb_enviar_valvula_zona(int zona, bool abierta)
{
    if (!s_mqtt_conectado) return;
    char json[64];
    snprintf(json, sizeof(json), "{\"%s\":[{\"valvula\":%s}]}", zonas_nombre(zona),
             abierta ? "true" : "false");
    esp_mqtt_client_publish(s_mqtt, "v1/gateway/telemetry", json, 0, 1, 0);
    ESP_LOGI(TAG, "Válvula -> %s", json);
}

void tb_enviar_estado_zona(int zona, const char *estado, float regado_l)
{
    if (!s_mqtt_conectado) return;
    char json[128];
    if (regado_l >= 0) {
        snprintf(json, sizeof(json), "{\"%s\":[{\"estado_riego\":\"%s\",\"regado_l\":%.2f}]}",
                 zonas_nombre(zona), estado, regado_l);
    } else {
        snprintf(json, sizeof(json), "{\"%s\":[{\"estado_riego\":\"%s\"}]}",
                 zonas_nombre(zona), estado);
    }
    esp_mqtt_client_publish(s_mqtt, "v1/gateway/telemetry", json, 0, 1, 0);
    ESP_LOGI(TAG, "Estado -> %s", json);
}

void tb_enviar_estado_centralita(const char *estado)
{
    if (!s_mqtt_conectado) return;
    char json[96];
    snprintf(json, sizeof(json), "{\"estado\":\"%s\"}", estado);
    esp_mqtt_client_publish(s_mqtt, "v1/devices/me/telemetry", json, 0, 1, 0);
    ESP_LOGI(TAG, "Centralita -> %s", json);
}

// Se envía como atributo de cliente de la CENTRALITA. En ThingsBoard llega como un
// "Post attributes" de la Centralita; la rule chain "Calculo Riego" lo divide en un
// mensaje por zona y cambia el origen a cada zona antes de calcular.
void tb_solicitar_riego(int numero, uint32_t zonas)
{
    if (!s_mqtt_conectado || zonas == 0) return;

    // Lista de nombres: "Zona 1","Zona 3"...
    char lista[MAX_ZONAS * 12];
    int n = 0;
    lista[0] = '\0';
    for (int i = 0; i < MAX_ZONAS; i++) {
        if (zonas & (1u << i)) {
            n += snprintf(lista + n, sizeof(lista) - n, "%s\"%s\"", n ? "," : "", zonas_nombre(i));
        }
    }
    char json[MAX_ZONAS * 12 + 64];
    snprintf(json, sizeof(json), "{\"solicitud_riego\":%d,\"zonas\":[%s]}", numero, lista);
    esp_mqtt_client_publish(s_mqtt, "v1/devices/me/attributes", json, 0, 1, 0);
    ESP_LOGI(TAG, "Solicitud de riego -> %s", json);
}

// Procesa un mensaje de v1/gateway/attributes (ThingsBoard cambia un atributo compartido):
//   {"device":"Zona 1","data":{"riego_litros":0.2}}
//   {"device":"Zona 1","data":{"habilitada":true}}
static void procesar_atributos(const char *datos, int len)
{
    cJSON *raiz = cJSON_ParseWithLength(datos, len);
    if (raiz == NULL) {
        ESP_LOGW(TAG, "JSON no válido");
        return;
    }
    cJSON *device = cJSON_GetObjectItem(raiz, "device");
    cJSON *data   = cJSON_GetObjectItem(raiz, "data");
    if (cJSON_IsString(device) && cJSON_IsObject(data)) {
        int zona = zonas_buscar(device->valuestring);
        cJSON *habilitada = cJSON_GetObjectItem(data, "habilitada");
        if (zona >= 0 && cJSON_IsBool(habilitada)) {
            zonas_set_habilitada(zona, cJSON_IsTrue(habilitada));
            if (!cJSON_IsTrue(habilitada)) valvula_cerrar(zona);   // al deshabilitar, se cierra su válvula
        }
        cJSON *litros = cJSON_GetObjectItem(data, "riego_litros");
        if (zona >= 0 && cJSON_IsNumber(litros)) {
            riego_litros_recibidos(zona, (float)litros->valuedouble);
        }
    }
    cJSON_Delete(raiz);   // liberar la memoria del JSON
}

// Procesa la respuesta a pedir_habilitada(), por v1/gateway/attributes/response:
//   {"id":0,"device":"Zona 1","value":true}
// Si la zona todavía no tiene el atributo, no llega "value": se toma como deshabilitada.
static void procesar_respuesta_atributo(const char *datos, int len)
{
    cJSON *raiz = cJSON_ParseWithLength(datos, len);
    if (raiz == NULL) return;
    cJSON *device = cJSON_GetObjectItem(raiz, "device");
    cJSON *value  = cJSON_GetObjectItem(raiz, "value");
    if (cJSON_IsString(device)) {
        int zona = zonas_buscar(device->valuestring);
        if (zona >= 0) {
            bool habilitada = cJSON_IsBool(value) && cJSON_IsTrue(value);
            zonas_set_habilitada(zona, habilitada);
            if (!habilitada) valvula_cerrar(zona);   // al deshabilitar, se cierra su válvula
            ESP_LOGI(TAG, "%s: habilitada = %s (según ThingsBoard)", zonas_nombre(zona),
                     habilitada ? "true" : "false");
        }
    }
    cJSON_Delete(raiz);
}

// Procesa una RPC que llega por v1/gateway/rpc:
//   {"device":"Zona 1","data":{"id":5,"method":"regar","params":{"litros":2}}}
// y responde por el mismo topic:
//   {"device":"Zona 1","id":5,"data":{"ok":true}}
static void procesar_rpc(const char *datos, int len)
{
    cJSON *raiz = cJSON_ParseWithLength(datos, len);
    if (raiz == NULL) {
        ESP_LOGW(TAG, "RPC: JSON no válido");
        return;
    }
    cJSON *device = cJSON_GetObjectItem(raiz, "device");
    cJSON *data   = cJSON_GetObjectItem(raiz, "data");
    cJSON *id     = cJSON_GetObjectItem(data, "id");
    cJSON *method = cJSON_GetObjectItem(data, "method");
    cJSON *params = cJSON_GetObjectItem(data, "params");

    if (cJSON_IsString(device) && cJSON_IsNumber(id) && cJSON_IsString(method)) {
        int zona = zonas_buscar(device->valuestring);
        bool ok = riego_rpc(zona, method->valuestring, params);   // la decisión la toma riego.c

        // Respuesta a ThingsBoard (para que el dashboard sepa si ha ido bien)
        char resp[96];
        snprintf(resp, sizeof(resp), "{\"device\":\"%s\",\"id\":%d,\"data\":{\"ok\":%s}}",
                 device->valuestring, id->valueint, ok ? "true" : "false");
        esp_mqtt_client_publish(s_mqtt, "v1/gateway/rpc", resp, 0, 1, 0);
    }
    cJSON_Delete(raiz);
}

// true si el topic del mensaje es exactamente "nombre" (el topic no acaba en '\0')
static bool topic_es(esp_mqtt_event_handle_t ev, const char *nombre)
{
    return ev->topic_len == (int)strlen(nombre) && strncmp(ev->topic, nombre, ev->topic_len) == 0;
}

static void manejador_mqtt(void *arg, esp_event_base_t base, int32_t id, void *datos)
{
    esp_mqtt_event_handle_t ev = datos;
    switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "Conectado a ThingsBoard");
        s_mqtt_conectado = true;
        // Primero las suscripciones, para no perder las respuestas al alta
        // Atributos compartidos de las zonas (riego_litros, habilitada)
        esp_mqtt_client_subscribe(s_mqtt, "v1/gateway/attributes", 1);
        // Respuestas cuando pedimos un atributo (habilitada)
        esp_mqtt_client_subscribe(s_mqtt, "v1/gateway/attributes/response", 1);
        // RPC de las zonas (riego manual)
        esp_mqtt_client_subscribe(s_mqtt, "v1/gateway/rpc", 1);
        zonas_dar_de_alta();   // en cada (re)conexión
        ota_tb_conectado(s_mqtt);   // OTA de ThingsBoard: suscripciones y versión instalada
        break;
    case MQTT_EVENT_DATA:
        if (ota_tb_datos(ev)) {
            break;   // era un mensaje de la OTA (firmware, atributos de la centralita, RPC)
        }
        if (topic_es(ev, "v1/gateway/attributes")) {
            procesar_atributos(ev->data, ev->data_len);
        } else if (topic_es(ev, "v1/gateway/attributes/response")) {
            procesar_respuesta_atributo(ev->data, ev->data_len);
        } else if (topic_es(ev, "v1/gateway/rpc")) {
            procesar_rpc(ev->data, ev->data_len);
        }
        break;
    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "Desconectado de ThingsBoard (se reconecta solo)");
        s_mqtt_conectado = false;
        ota_tb_desconectado();
        break;
    case MQTT_EVENT_ERROR:
        ESP_LOGE(TAG, "Error MQTT");
        break;
    default:
        break;
    }
}

void tb_iniciar(void)
{
    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = CONFIG_TB_BROKER_URI,
        .credentials.username = CONFIG_TB_ACCESS_TOKEN,   // en ThingsBoard el token va como usuario
    };
    s_mqtt = esp_mqtt_client_init(&cfg);
    esp_mqtt_client_register_event(s_mqtt, ESP_EVENT_ANY_ID, manejador_mqtt, NULL);
    esp_mqtt_client_start(s_mqtt);
}
