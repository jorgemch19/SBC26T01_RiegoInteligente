// Centralita de riego - Arranque: WiFi + hora (SNTP) + ThingsBoard, y bucle principal.
#include <string.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "zonas.h"
#include "wifi_sta.h"
#include "hora.h"
#include "tb_gateway.h"
#include "riego.h"
#include "datos_falsos.h"
#include "espnow_nodos.h"
#include "lluvia.h"
#include "valvula.h"
#include "ota.h"

static const char *TAG = "centralita";

#define PERIODO_BUCLE_S   10   // lo que dura una vuelta del bucle principal
#define PRIMER_CALCULO_S  60   // primer cálculo de riego al minuto de arrancar (para no esperar)

// Pide el primer cálculo del riego al minuto de arrancar y, desde ese momento,
// cada CONFIG_RIEGO_INTERVALO_PRUEBA_MIN minutos. Se llama en cada vuelta del bucle.
static void comprobar_riego_programado(void)
{
    static int vueltas = 0;
    static bool s_primero_hecho = false;
    const int vueltas_riego = CONFIG_RIEGO_INTERVALO_PRUEBA_MIN * 60 / PERIODO_BUCLE_S;
    vueltas++;

    if (!s_primero_hecho) {
        // Si aún no se puede (sin ThingsBoard o sin zonas habilitadas), se reintenta en cada vuelta
        if (vueltas >= PRIMER_CALCULO_S / PERIODO_BUCLE_S && riego_solicitar_todas()) {
            s_primero_hecho = true;
            vueltas = 0;   // a partir de aquí se cuenta el intervalo normal
        }
        return;
    }
    if (vueltas >= vueltas_riego) {
        vueltas = 0;
        riego_solicitar_todas();
    }
}

// Muestra la hora y cada cuánto se calcula el riego, una sola vez, en cuanto hay hora.
static void mostrar_modo_riego(void)
{
    static bool s_mostrado = false;
    if (s_mostrado || !hora_sincronizada()) return;
    s_mostrado = true;
    time_t ahora = time(NULL);
    struct tm t;
    localtime_r(&ahora, &t);
    ESP_LOGI(TAG, "Primer cálculo de riego al minuto de arrancar y luego cada %d min (ahora son %02d:%02d)",
             CONFIG_RIEGO_INTERVALO_PRUEBA_MIN, t.tm_hour, t.tm_min);
}

void app_main(void)
{
    valvula_iniciar();   // lo primero: relés en reposo (válvulas cerradas)

    // Comprobamos que se ha rellenado menuconfig
    // (el WiFi puede estar vacío: entonces se abre el portal de configuración)
    if (strlen(CONFIG_TB_BROKER_URI) == 0 || strlen(CONFIG_TB_ACCESS_TOKEN) == 0) {
        ESP_LOGE(TAG, "Falta configurar ThingsBoard en menuconfig");
        return;
    }

    // NVS: lo necesita el WiFi
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    zonas_iniciar();          // zonas conocidas (guardadas en NVS)
    riego_iniciar();          // cola y tarea de riego

    wifi_sta_conectar();
    espnow_nodos_iniciar();   // recibe los datos de los esclavos (con el WiFi ya conectado)
    lluvia_iniciar();         // sensor de lluvia por pulsos
    hora_iniciar();
    tb_iniciar();
    ota_iniciar();            // OTA: validación del arranque (rollback) y GitHub

    // Cada 10 s: estado de la centralita. Los datos de las zonas llegan solos desde los
    // esclavos (ESP-NOW); con CONFIG_USAR_DATOS_FALSOS se inventan, como antes.
    // El cálculo del riego se pide cada N minutos (menuconfig) o con el botón del dashboard.
    while (1) {
        mostrar_modo_riego();
        vTaskDelay(pdMS_TO_TICKS(PERIODO_BUCLE_S * 1000));
#if CONFIG_USAR_DATOS_FALSOS
        for (int i = 0; i < DATOS_FALSOS_ZONAS; i++) {
            float t, h;
            datos_falsos_generar(i, &t, &h);
            tb_enviar_zona(i, t, h);
        }
#endif
        tb_enviar_centralita(lluvia_detectada(), valvula_abierta(0), valvula_abierta(1));

        riego_tick();   // reintentos y zonas pendientes por lluvia
        comprobar_riego_programado();
    }
}
