// valvula.h - Electroválvulas de la centralita (un relé o salida por zona).
// Zona 0 ("Zona 1") = relé real; zona 1 ("Zona 2") = LED de prueba.
// Las zonas sin salida (de la 3 en adelante) no tienen válvula.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define NUM_VALVULAS 2

// Pone todas las salidas en reposo (cerradas). Llamar LO PRIMERO en app_main.
void valvula_iniciar(void);

// true si la zona tiene una salida (relé o LED) asignada.
bool valvula_existe(int zona);

// Abre la válvula de la zona durante 'segundos' y la cierra sola al acabar.
// Solo una válvula abierta a la vez: cierra las demás antes de abrir.
// Rechaza menos de CONFIG_VALVULA_TIEMPO_MIN_S y recorta a CONFIG_VALVULA_TIEMPO_MAX_S.
esp_err_t valvula_abrir(int zona, uint32_t segundos);

void valvula_cerrar(int zona);

// Con true cierra todas y no deja abrir ninguna (lluvia). Con false vuelve a permitirlo.
void valvula_bloquear(bool bloquear);

bool valvula_abierta(int zona);

// Función a la que se llama cada vez que una válvula se abre o se cierra.
// Se llama con el mutex de las válvulas cogido: debe ser muy corta, no esperar (nada de
// publicar por MQTT) y NO llamar a valvula_abrir/cerrar/bloquear.
typedef void (*valvula_aviso_t)(int zona, bool abierta);
void valvula_al_cambiar(valvula_aviso_t aviso);
