// Lógica de riego de la centralita.
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "zonas.h"
#include "tb_gateway.h"
#include "riego.h"
#include "valvula.h"

static const char *TAG = "centralita";

// Número de solicitud de cálculo de riego (va subiendo para distinguir unas de otras)
static int s_num_solicitud = 0;

// true mientras el sensor de lluvia detecta lluvia
static volatile bool s_lloviendo = false;

// ---- Cola de riego: las zonas se riegan de una en una ----
typedef struct {
    int   zona;
    float litros;
} pedido_riego_t;

static QueueHandle_t s_cola;
static uint32_t s_en_cola;   // bit por zona: pendiente o regándose
static portMUX_TYPE s_cola_mux = portMUX_INITIALIZER_UNLOCKED;

// ---- Ciclo de riego (protegido con s_cola_mux) ----
static float    s_regado_ciclo_l[MAX_ZONAS];   // litros regados en el ciclo actual
static uint32_t s_pendiente_lluvia;            // bit por zona: le falta riego por la lluvia

// ---- Reintentos si ThingsBoard no contesta ----
#define ESPERA_RESPUESTA_US  (120 * 1000000LL)
#define MAX_INTENTOS         3
static int64_t s_t_solicitud;            // cuándo se pidió el cálculo del ciclo
static int s_intentos = 0;               // 0 = no se espera respuesta
static volatile bool s_respuesta = false;

// Si está lloviendo, apunta la zona como pendiente y devuelve true.
// La comprobación y la marca van juntas: así no se pierde una zona si deja de llover justo entonces.
static bool marcar_pendiente_si_llueve(int zona)
{
    taskENTER_CRITICAL(&s_cola_mux);
    bool llueve = s_lloviendo;
    if (llueve) s_pendiente_lluvia |= (1u << zona);
    taskEXIT_CRITICAL(&s_cola_mux);
    return llueve;
}

static float regado_ciclo(int zona)
{
    taskENTER_CRITICAL(&s_cola_mux);
    float litros = s_regado_ciclo_l[zona];
    taskEXIT_CRITICAL(&s_cola_mux);
    return litros;
}

static void sumar_regado(int zona, float litros)
{
    taskENTER_CRITICAL(&s_cola_mux);
    s_regado_ciclo_l[zona] += litros;
    taskEXIT_CRITICAL(&s_cola_mux);
}

static void quitar_de_cola(int zona)
{
    taskENTER_CRITICAL(&s_cola_mux);
    s_en_cola &= ~(1u << zona);
    taskEXIT_CRITICAL(&s_cola_mux);
}

// Pone una zona en la cola. false si ya estaba (pendiente o regándose) o si la cola está llena.
static bool encolar(int zona, float litros)
{
    bool nueva = false;
    taskENTER_CRITICAL(&s_cola_mux);
    if (!(s_en_cola & (1u << zona))) {
        s_en_cola |= (1u << zona);
        nueva = true;
    }
    taskEXIT_CRITICAL(&s_cola_mux);
    if (!nueva) {
        ESP_LOGW(TAG, "%s ya está en la cola de riego", zonas_nombre(zona));
        return false;
    }
    // Antes de meterla en la cola: si no, "en_cola" podría llegar después de "regando"
    tb_enviar_estado_zona(zona, "en_cola", -1);
    pedido_riego_t p = { .zona = zona, .litros = litros };
    if (xQueueSend(s_cola, &p, 0) != pdTRUE) {
        quitar_de_cola(zona);
        tb_enviar_estado_zona(zona, "error", -1);
        ESP_LOGW(TAG, "Cola de riego llena, %s no se riega", zonas_nombre(zona));
        return false;
    }
    ESP_LOGI(TAG, "%s en cola: %.2f L", zonas_nombre(zona), litros);
    return true;
}

static uint32_t litros_a_segundos(float litros)
{
    return (uint32_t)lroundf(litros * 1000.0f / CONFIG_VALVULA_CAUDAL_ML_S);
}

// Riega una zona y espera a que su válvula se cierre (por tiempo, lluvia o "cerrar").
static void regar_zona(int zona, float litros)
{
    const char *nombre = zonas_nombre(zona);
    if (!zonas_habilitada(zona)) {
        ESP_LOGW(TAG, "%s deshabilitada, no se riega", nombre);
        return;
    }
    if (marcar_pendiente_si_llueve(zona)) {
        ESP_LOGW(TAG, "%s: está lloviendo, riego pendiente", nombre);
        tb_enviar_estado_zona(zona, "pausado_lluvia", -1);
        return;
    }
    if (!valvula_existe(zona)) {
        ESP_LOGI(TAG, "%s: %.2f L calculados, pero no tiene válvula", nombre, litros);
        tb_enviar_estado_zona(zona, "sin_valvula", -1);
        return;
    }
    uint32_t segundos = litros_a_segundos(litros);
    if (segundos < CONFIG_VALVULA_TIEMPO_MIN_S) {
        ESP_LOGI(TAG, "%s: %.2f L = %lu s, menos del mínimo (%d s): no se riega",
                 nombre, litros, (unsigned long)segundos, CONFIG_VALVULA_TIEMPO_MIN_S);
        tb_enviar_estado_zona(zona, "menos_del_minimo", -1);
        return;
    }
    ESP_LOGI(TAG, "%s: regando %.2f L (%lu s a %d ml/s)",
             nombre, litros, (unsigned long)segundos, CONFIG_VALVULA_CAUDAL_ML_S);
    int64_t inicio = esp_timer_get_time();
    if (valvula_abrir(zona, segundos) != ESP_OK) {
        // Puede haber empezado a llover justo antes de abrir
        tb_enviar_estado_zona(zona, marcar_pendiente_si_llueve(zona) ? "pausado_lluvia" : "error", -1);
        return;
    }
    char texto[32];
    snprintf(texto, sizeof(texto), "regando %s", nombre);
    tb_enviar_estado_zona(zona, "regando", -1);
    tb_enviar_estado_centralita(texto);
    while (valvula_abierta(zona)) {
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    float s_reales = (esp_timer_get_time() - inicio) / 1e6f;
    float regado = s_reales * CONFIG_VALVULA_CAUDAL_ML_S / 1000.0f;
    float s_pedidos = segundos > CONFIG_VALVULA_TIEMPO_MAX_S ? CONFIG_VALVULA_TIEMPO_MAX_S : segundos;
    sumar_regado(zona, regado);
    float acumulado = regado_ciclo(zona);
    bool llueve = marcar_pendiente_si_llueve(zona);
    const char *estado = llueve ? "pausado_lluvia"
                       : (s_reales + 1.0f < s_pedidos) ? "interrumpido" : "regada";
    ESP_LOGI(TAG, "%s: fin del riego (%s), %.0f s abierta = %.2f L aprox. (%.2f L en este ciclo)",
             nombre, estado, s_reales, regado, acumulado);
    tb_enviar_estado_zona(zona, estado, acumulado);
    tb_enviar_estado_centralita(llueve ? "bloqueada por lluvia" : "reposo");
}

static void tarea_riego(void *arg)
{
    pedido_riego_t p;
    for (;;) {
        xQueueReceive(s_cola, &p, portMAX_DELAY);
        regar_zona(p.zona, p.litros);
        quitar_de_cola(p.zona);
    }
}

// ---- Avisos de las válvulas ----
// valvula.c avisa con su mutex cogido. Si publicáramos ahí por MQTT habría riesgo de bloqueo:
// nosotros esperaríamos al cliente MQTT y la tarea MQTT (una RPC "cerrar") al mutex.
// Por eso solo se apunta en una cola y lo publica otra tarea.
typedef struct {
    int  zona;
    bool abierta;
} aviso_valvula_t;

static QueueHandle_t s_avisos;

static void aviso_valvula(int zona, bool abierta)
{
    aviso_valvula_t a = { .zona = zona, .abierta = abierta };
    xQueueSend(s_avisos, &a, 0);
}

static void tarea_avisos(void *arg)
{
    aviso_valvula_t a;
    for (;;) {
        xQueueReceive(s_avisos, &a, portMAX_DELAY);
        tb_enviar_valvula_zona(a.zona, a.abierta);
        // los pilotos del dashboard, al momento
        tb_enviar_centralita(s_lloviendo, valvula_abierta(0), valvula_abierta(1));
    }
}

void riego_iniciar(void)
{
    s_avisos = xQueueCreate(16, sizeof(aviso_valvula_t));
    xTaskCreate(tarea_avisos, "avisos", 4096, NULL, 4, NULL);
    valvula_al_cambiar(aviso_valvula);

    s_cola = xQueueCreate(MAX_ZONAS, sizeof(pedido_riego_t));
    xTaskCreate(tarea_riego, "riego", 4096, NULL, 5, NULL);
}

void riego_litros_recibidos(int zona, float litros)
{
    if (zona < 0 || zona >= MAX_ZONAS) return;
    s_respuesta = true;   // ThingsBoard ha contestado
    if (!zonas_habilitada(zona)) {
        ESP_LOGW(TAG, "%s: riego de %.2f L IGNORADO (zona deshabilitada)", zonas_nombre(zona), litros);
        return;
    }
    if (marcar_pendiente_si_llueve(zona)) {
        ESP_LOGW(TAG, "%s: llueve, riego pendiente", zonas_nombre(zona));
        tb_enviar_estado_zona(zona, "pausado_lluvia", -1);
        return;
    }
    // Se descuenta lo que ya se ha regado en este ciclo
    float regado = regado_ciclo(zona);
    float neto = litros - regado;
    if (neto <= 0.0f) {
        ESP_LOGI(TAG, "%s: ya ha recibido %.2f L de %.2f L, no falta riego",
                 zonas_nombre(zona), regado, litros);
        tb_enviar_estado_zona(zona, "completa", regado);
        return;
    }
    // Solo entra en la cola lo que de verdad se va a regar
    if (!valvula_existe(zona)) {
        ESP_LOGI(TAG, "%s: %.2f L calculados, pero no tiene válvula", zonas_nombre(zona), neto);
        tb_enviar_estado_zona(zona, "sin_valvula", -1);
        return;
    }
    uint32_t segundos = litros_a_segundos(neto);
    if (segundos < CONFIG_VALVULA_TIEMPO_MIN_S) {
        ESP_LOGI(TAG, "%s: faltan %.2f L = %lu s, menos del mínimo: no se riega",
                 zonas_nombre(zona), neto, (unsigned long)segundos);
        tb_enviar_estado_zona(zona, "menos_del_minimo", regado);
        return;
    }
    ESP_LOGI(TAG, "%s: pedido %.2f L, ya regados %.2f L, faltan %.2f L",
             zonas_nombre(zona), litros, regado, neto);
    encolar(zona, neto);
}

void riego_lluvia_cambio(bool llueve)
{
    if (llueve == s_lloviendo) return;
    if (llueve) {
        s_lloviendo = true;
        valvula_bloquear(true);   // se cierran todas y no se pueden abrir
        ESP_LOGW(TAG, "Lluvia detectada: riego EN PAUSA hasta que deje de llover");
        tb_enviar_estado_centralita("bloqueada por lluvia");
        // La tarea de riego apunta como pendientes las zonas que regaban o esperaban en la cola
        return;
    }

    // Deja de llover: solo se desbloquea. El cálculo de las pendientes lo pide riego_tick
    // (así no se pierden si ahora no hay conexión).
    valvula_bloquear(false);
    taskENTER_CRITICAL(&s_cola_mux);
    s_lloviendo = false;
    taskEXIT_CRITICAL(&s_cola_mux);
    ESP_LOGI(TAG, "Ha dejado de llover");
    tb_enviar_estado_centralita("reposo");
}

bool riego_rpc(int zona, const char *metodo, const cJSON *params)
{
    // "cerrar" va antes del rechazo de zonas deshabilitadas: siempre se puede cerrar
    if (zona >= 0 && zona < MAX_ZONAS && strcmp(metodo, "cerrar") == 0) {
        valvula_cerrar(zona);
        ESP_LOGI(TAG, "%s: cierre manual", zonas_nombre(zona));
        return true;
    }
    if (zona >= 0 && !zonas_habilitada(zona)) {
        ESP_LOGW(TAG, "RPC %s de %s RECHAZADA (zona deshabilitada)", metodo, zonas_nombre(zona));
        return false;
    }
    if (zona >= 0 && strcmp(metodo, "regar") == 0) {
        const cJSON *litros = cJSON_GetObjectItem(params, "litros");
        if (cJSON_IsNumber(litros)) {
            if (s_lloviendo) {
                ESP_LOGW(TAG, "RPC: regar %s RECHAZADO (está lloviendo)", zonas_nombre(zona));
                return false;
            }
            if (litros->valuedouble <= 0) {   // un negativo daría un tiempo enorme en uint32_t
                ESP_LOGW(TAG, "RPC: regar %s RECHAZADO (litros no válidos)", zonas_nombre(zona));
                return false;
            }
            if (!valvula_existe(zona)) {
                ESP_LOGW(TAG, "%s no tiene válvula", zonas_nombre(zona));
                return false;
            }
            ESP_LOGI(TAG, "RPC: regar %s con %.2f L (manual)", zonas_nombre(zona), litros->valuedouble);
            return encolar(zona, (float)litros->valuedouble);
        }
        return false;
    } else if (zona >= 0 && strcmp(metodo, "calcular") == 0) {
        // Botón "calcular riego ahora" del dashboard (para la demo)
        ESP_LOGI(TAG, "RPC: calcular riego de %s ahora", zonas_nombre(zona));
        s_num_solicitud++;
        tb_solicitar_riego(s_num_solicitud, 1u << zona);   // solo esta zona
        return true;
    } else if (zona >= 0 && strcmp(metodo, "abrir_segundos") == 0) {
        if (s_lloviendo) {
            ESP_LOGW(TAG, "%s: está lloviendo, no se abre", zonas_nombre(zona));
            return false;
        }
        if (!valvula_existe(zona)) {
            ESP_LOGW(TAG, "%s no tiene válvula", zonas_nombre(zona));
            return false;
        }
        const cJSON *seg = cJSON_GetObjectItem(params, "segundos");
        if (!cJSON_IsNumber(seg) || seg->valuedouble <= 0) {
            ESP_LOGW(TAG, "%s: falta \"segundos\"", zonas_nombre(zona));
            return false;
        }
        return valvula_abrir(zona, (uint32_t)seg->valuedouble) == ESP_OK;
    }
    ESP_LOGW(TAG, "RPC desconocida: %s", metodo);
    return false;
}

bool riego_solicitar_todas(void)
{
    // Primero se mira si hay zonas: sin ninguna habilitada no empieza el ciclo.
    uint32_t zonas = 0;
    for (int i = 0; i < MAX_ZONAS; i++) {
        if (zonas_habilitada(i)) zonas |= (1u << i);
    }
    static bool s_avisado = false;   // para no repetir el aviso en cada reintento
    if (zonas == 0 || !tb_conectado()) {
        if (!s_avisado) {
            ESP_LOGI(TAG, "%s: no se pide el cálculo de riego",
                     zonas == 0 ? "No hay zonas habilitadas" : "Sin conexión con ThingsBoard");
        }
        s_avisado = true;
        return false;
    }
    s_avisado = false;

    // Ciclo nuevo: se olvida lo regado y lo pendiente del anterior
    taskENTER_CRITICAL(&s_cola_mux);
    for (int i = 0; i < MAX_ZONAS; i++) {
        s_regado_ciclo_l[i] = 0;
    }
    s_pendiente_lluvia = 0;
    taskEXIT_CRITICAL(&s_cola_mux);
    ESP_LOGI(TAG, "Nuevo ciclo de riego");

    // Una sola solicitud con todas las zonas conocidas Y habilitadas
    s_respuesta = false;   // antes de pedir, por si contesta enseguida
    s_intentos = 1;
    s_t_solicitud = esp_timer_get_time();
    s_num_solicitud++;
    tb_solicitar_riego(s_num_solicitud, zonas);
    return true;
}

// Máscara de las zonas de "zonas" que están habilitadas
static uint32_t solo_habilitadas(uint32_t zonas)
{
    uint32_t mascara = 0;
    for (int i = 0; i < MAX_ZONAS; i++) {
        if ((zonas & (1u << i)) && zonas_habilitada(i)) mascara |= (1u << i);
    }
    return mascara;
}

void riego_tick(void)
{
    // 1. ThingsBoard no contesta: se repite la solicitud, sin empezar un ciclo nuevo
    if (s_respuesta) {
        s_intentos = 0;
    } else if (s_intentos > 0 && esp_timer_get_time() - s_t_solicitud > ESPERA_RESPUESTA_US) {
        if (s_intentos >= MAX_INTENTOS) {
            ESP_LOGW(TAG, "ThingsBoard no ha respondido tras %d intentos: no se riega", MAX_INTENTOS);
            s_intentos = 0;
        } else if (tb_conectado()) {
            uint32_t zonas = solo_habilitadas(UINT32_MAX);
            s_intentos++;
            s_t_solicitud = esp_timer_get_time();
            ESP_LOGW(TAG, "ThingsBoard no ha respondido: reintento %d", s_intentos - 1);
            s_num_solicitud++;
            tb_solicitar_riego(s_num_solicitud, zonas);
        }
    }

    // 2. Zonas pendientes por la lluvia: cuando deja de llover se recalculan
    if (!s_lloviendo && tb_conectado()) {
        taskENTER_CRITICAL(&s_cola_mux);
        uint32_t pendientes = s_pendiente_lluvia;
        s_pendiente_lluvia = 0;
        taskEXIT_CRITICAL(&s_cola_mux);
        if (pendientes != 0) {
            uint32_t zonas = solo_habilitadas(pendientes);
            if (zonas != 0) {
                ESP_LOGI(TAG, "Recalculando %d zonas pendientes", __builtin_popcount(zonas));
                s_num_solicitud++;
                tb_solicitar_riego(s_num_solicitud, zonas);
            }
        }
    }
}
