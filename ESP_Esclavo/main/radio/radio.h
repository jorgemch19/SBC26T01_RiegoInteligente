// WiFi (modo STA, sin conectar a ningún router) + ESP-NOW en Long Range.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_now.h"

// Inicializa NVS, WiFi y ESP-NOW (protocolo LR + b/g/n).
//  mac_propia : MAC fija a usar (NULL = la de fábrica)
//  canal      : canal WiFi/ESP-NOW
//  cb_recibir : callback de recepción (NULL si no se recibe nada)
void radio_init(const uint8_t *mac_propia, uint8_t canal, esp_now_recv_cb_t cb_recibir);

esp_err_t radio_set_canal(uint8_t canal);

// Registra un peer (si no existía) y fija la velocidad LR hacia él.
esp_err_t radio_add_peer(const uint8_t *mac);

// Envía datos por ESP-NOW (el peer debe estar registrado).
esp_err_t radio_enviar(const uint8_t *mac, const void *datos, size_t len);

// Apaga ESP-NOW y el WiFi (antes de entrar en deep sleep).
void radio_apagar(void);
