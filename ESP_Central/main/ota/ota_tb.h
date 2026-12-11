#pragma once

#include <stdbool.h>
#include "mqtt_client.h"

void ota_tb_conectado(esp_mqtt_client_handle_t cliente);

void ota_tb_desconectado(void);

bool ota_tb_datos(esp_mqtt_event_handle_t ev);
