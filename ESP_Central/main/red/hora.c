// Hora (SNTP). La ESP32 no tiene reloj con pila: al arrancar cree que es 1/1/1970.
// Pedimos la hora a un servidor de Internet y ponemos la zona horaria de España.
#include <stdlib.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "hora.h"

static const char *TAG = "centralita";

// Sin sincronizar, el reloj empieza en 1970
bool hora_sincronizada(void)
{
    time_t ahora = time(NULL);
    struct tm t;
    localtime_r(&ahora, &t);
    return t.tm_year + 1900 >= 2024;
}

bool hora_iniciar(void)
{
    setenv("TZ", "CET-1CEST,M3.5.0/2,M10.5.0/3", 1);
    tzset();

    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&cfg);   // a partir de aquí se resincroniza sola cada cierto tiempo

    if (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(15000)) != ESP_OK) {
        ESP_LOGW(TAG, "No se ha podido obtener la hora (se seguirá intentando)");
        return false;
    }

    time_t ahora = time(NULL);
    struct tm t;
    localtime_r(&ahora, &t);
    char texto[32];
    strftime(texto, sizeof(texto), "%d/%m/%Y %H:%M:%S", &t);
    ESP_LOGI(TAG, "Hora local: %s", texto);
    return true;
}
