#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

typedef enum {
    OTA_ORIGEN_THINGSBOARD,
    OTA_ORIGEN_GITHUB,
} ota_origen_t;

// Valida el arranque (rollback) y activa la comprobación periódica de GitHub.
void ota_iniciar(void);

const char *ota_version_actual(void);
const char *ota_nombre_proyecto(void);

int ota_comparar_versiones(const char *a, const char *b);

bool ota_empezar(ota_origen_t origen, size_t tamano);
esp_err_t ota_escribir(const void *datos, size_t len);

esp_err_t ota_terminar(const char *sha256_hex);

void ota_cancelar(void);

bool ota_en_curso(void);
size_t ota_bytes_escritos(void);

void ota_reiniciar_cuando_seguro(void);
