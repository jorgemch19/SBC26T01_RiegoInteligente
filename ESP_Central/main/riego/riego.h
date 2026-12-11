// Lógica de riego de la centralita (qué se hace con lo que llega de ThingsBoard).
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "cJSON.h"

// Crea la cola y la tarea de riego. Llamar antes de tb_iniciar.
void riego_iniciar(void);

// ThingsBoard ha enviado el atributo compartido riego_litros de una zona.
void riego_litros_recibidos(int zona, float litros);

// Ejecuta una RPC de una zona (zona = -1 si el dispositivo no existe).
// Devuelve true si ha ido bien (es lo que se responde a ThingsBoard).
bool riego_rpc(int zona, const char *metodo, const cJSON *params);

// Pide a ThingsBoard el cálculo del riego de todas las zonas.
// Devuelve false (y no empieza el ciclo) si no hay zonas habilitadas o no hay conexión.
bool riego_solicitar_todas(void);

// Tareas periódicas (reintentos y zonas pendientes por lluvia). Llamar en cada vuelta del bucle.
void riego_tick(void);

// El sensor de lluvia ha cambiado de estado (true = está lloviendo).
// Mientras llueve el riego está en pausa; al parar se recalcula y se riega lo que falte.
void riego_lluvia_cambio(bool llueve);
