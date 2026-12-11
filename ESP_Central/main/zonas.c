// Zonas de riego conocidas por la centralita.
// Se guardan en NVS como dos números de 32 bits (un bit por zona):
//   "conocidas":   bit i a 1 = la zona i ha enviado datos alguna vez
//   "habilitadas": bit i a 1 = la zona i está habilitada en ThingsBoard
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "esp_log.h"
#include "nvs.h"
#include "zonas.h"

_Static_assert(MAX_ZONAS <= 32, "Las zonas se guardan en un uint32_t: máximo 32");

static const char *TAG = "zonas";

#define NVS_ESPACIO  "zonas"
#define NVS_CLAVE    "conocidas"
#define NVS_CLAVE_H  "habilitadas"

static uint32_t s_conocidas = 0;               // bit i = zona i conocida
static uint32_t s_habilitadas = 0;             // bit i = zona i habilitada
static char s_nombre[MAX_ZONAS][12];           // "Zona 1", "Zona 2"...

static void guardar(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_ESPACIO, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGW(TAG, "No se pudo abrir la NVS");
        return;
    }
    nvs_set_u32(h, NVS_CLAVE, s_conocidas);
    nvs_set_u32(h, NVS_CLAVE_H, s_habilitadas);
    nvs_commit(h);
    nvs_close(h);
}

void zonas_iniciar(void)
{
    for (int i = 0; i < MAX_ZONAS; i++) {
        snprintf(s_nombre[i], sizeof(s_nombre[i]), "Zona %d", i + 1);
    }

    nvs_handle_t h;
    if (nvs_open(NVS_ESPACIO, NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u32(h, NVS_CLAVE, &s_conocidas);     // si no existe, se queda en 0
        nvs_get_u32(h, NVS_CLAVE_H, &s_habilitadas);
        nvs_close(h);
    }

    for (int i = 0; i < MAX_ZONAS; i++) {
        if (zonas_conocida(i)) {
            ESP_LOGI(TAG, "%s conocida (guardada en NVS), %s", s_nombre[i],
                     zonas_habilitada(i) ? "habilitada" : "DESHABILITADA");
        }
    }
    if (s_conocidas == 0) {
        ESP_LOGI(TAG, "Ninguna zona conocida todavía: aparecerán cuando envíen los esclavos");
    }
}

bool zonas_conocida(int zona)
{
    return zona >= 0 && zona < MAX_ZONAS && (s_conocidas & (1u << zona));
}

bool zonas_registrar(int zona)
{
    if (zona < 0 || zona >= MAX_ZONAS || zonas_conocida(zona)) {
        return false;
    }
    s_conocidas |= (1u << zona);
    guardar();
    ESP_LOGI(TAG, "Zona NUEVA: %s", s_nombre[zona]);
    return true;
}

bool zonas_habilitada(int zona)
{
    return zonas_conocida(zona) && (s_habilitadas & (1u << zona));
}

bool zonas_set_habilitada(int zona, bool habilitada)
{
    if (!zonas_conocida(zona) || zonas_habilitada(zona) == habilitada) {
        return false;
    }
    if (habilitada) {
        s_habilitadas |= (1u << zona);
    } else {
        s_habilitadas &= ~(1u << zona);
    }
    guardar();
    ESP_LOGI(TAG, "%s: %s", s_nombre[zona], habilitada ? "HABILITADA" : "DESHABILITADA");
    return true;
}

const char *zonas_nombre(int zona)
{
    if (zona < 0 || zona >= MAX_ZONAS) return "Zona ?";
    return s_nombre[zona];
}

int zonas_buscar(const char *nombre)
{
    int id;
    if (sscanf(nombre, "Zona %d", &id) != 1) return -1;
    int zona = id - 1;
    return zonas_conocida(zona) ? zona : -1;
}
