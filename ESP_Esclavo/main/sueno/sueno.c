// Deep sleep del esclavo.
// En deep sleep se apaga casi todo; solo sigue vivo el RTC (reloj + un poco de RAM).
// Las variables marcadas con RTC_DATA_ATTR se guardan en esa RAM y no se pierden.
#include "sueno.h"

#include <inttypes.h>
#include "esp_attr.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_sleep.h"
#include "esp_timer.h"

static const char *TAG = "SUENO";

// Estas variables sobreviven al deep sleep
RTC_DATA_ATTR static uint32_t s_ciclo = 0;
RTC_DATA_ATTR static bool s_ciclo_inicializado = false;

uint32_t sueno_nuevo_ciclo(void)
{
    if (!s_ciclo_inicializado) {
        s_ciclo = (esp_random() ^ (uint32_t)esp_timer_get_time()) & 0xFFFF;
        s_ciclo_inicializado = true;
    }
    s_ciclo++;
    return s_ciclo;
}

bool sueno_desperto_por_timer(void)
{
    return esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER;
}

void sueno_dormir(uint32_t segundos)
{
    ESP_LOGI(TAG, "Deep sleep durante %" PRIu32 " s", segundos);
    ESP_ERROR_CHECK(esp_sleep_enable_timer_wakeup((uint64_t)segundos * 1000000ULL));
    esp_deep_sleep_start();
}
