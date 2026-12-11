#include "radio.h"

#include <string.h>
#include "esp_log.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_now.h"
#include "esp_idf_version.h"
#include "nvs_flash.h"

static const char *TAG = "RADIO";

// Velocidad Long Range. Alternativa: WIFI_PHY_RATE_LORA_500K (más rápida, menos alcance)
#define LR_RATE  WIFI_PHY_RATE_LORA_250K
#define PAIS_WIFI  "ES"


#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
static void al_enviar(const esp_now_send_info_t *info, esp_now_send_status_t status)
#else
static void al_enviar(const uint8_t *mac, esp_now_send_status_t status)
#endif
{
    if (status == ESP_NOW_SEND_SUCCESS) {
        ESP_LOGD(TAG, "Entrega MAC: OK");
    } else {
        ESP_LOGW(TAG, "Entrega MAC: FALLO");
    }
}

void radio_init(const uint8_t *mac_propia, uint8_t canal, esp_now_recv_cb_t cb_recibir)
{
    // NVS es necesario para el WiFi
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    
    ESP_ERROR_CHECK(ret);

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    if (mac_propia != NULL) {
        ESP_ERROR_CHECK(esp_wifi_set_mac(WIFI_IF_STA, mac_propia));  // antes de start()
    }
    ESP_ERROR_CHECK(esp_wifi_set_country_code(PAIS_WIFI, false));
    ESP_ERROR_CHECK(esp_wifi_start());
    // LR junto con b/g/n (así el central podrá conectarse al router en la fase 2)
    ESP_ERROR_CHECK(esp_wifi_set_protocol(WIFI_IF_STA,
        WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N | WIFI_PROTOCOL_LR));
    ESP_ERROR_CHECK(esp_wifi_set_channel(canal, WIFI_SECOND_CHAN_NONE));

    ESP_ERROR_CHECK(esp_now_init());
    ESP_ERROR_CHECK(esp_now_register_send_cb(al_enviar));
    if (cb_recibir != NULL) {
        ESP_ERROR_CHECK(esp_now_register_recv_cb(cb_recibir));
    }
}

esp_err_t radio_set_canal(uint8_t canal)
{
    return esp_wifi_set_channel(canal, WIFI_SECOND_CHAN_NONE);
}

esp_err_t radio_add_peer(const uint8_t *mac)
{
    if (!esp_now_is_peer_exist(mac)) {
        esp_now_peer_info_t peer = {0};
        memcpy(peer.peer_addr, mac, ESP_NOW_ETH_ALEN);
        peer.channel = 0;            // 0 = canal actual
        peer.ifidx = WIFI_IF_STA;
        peer.encrypt = false;
        esp_err_t r = esp_now_add_peer(&peer);
        if (r != ESP_OK) {
            return r;
        }
    }

    esp_now_rate_config_t rate = {
        .phymode = WIFI_PHY_MODE_LR,
        .rate = LR_RATE,
        .ersu = false,
        .dcm = false,
    };
    return esp_now_set_peer_rate_config(mac, &rate);
}

esp_err_t radio_enviar(const uint8_t *mac, const void *datos, size_t len)
{
    return esp_now_send(mac, (const uint8_t *)datos, len);
}

void radio_apagar(void)
{
    esp_now_deinit();
    esp_wifi_stop();
}
