// Comunicación con ThingsBoard por MQTT (la centralita hace de gateway de las zonas).
#pragma once
#include <stdbool.h>
#include <stdint.h>

// Conecta con el broker MQTT de ThingsBoard (la conexión sigue en segundo plano).
void tb_iniciar(void);

// true si ahora mismo hay conexión con ThingsBoard
bool tb_conectado(void);

// Telemetría de una zona: {"Zona 1":[{"temperatura":21.5,"humedad_suelo":45.0}]}
void tb_enviar_zona(int zona, float temperatura, float humedad_suelo);

// Telemetría propia de la centralita: {"lluvia":false,"valvula_1":false,"valvula_2":false}
void tb_enviar_centralita(bool lluvia, bool valvula1, bool valvula2);

// Telemetría de la zona por el gateway: {"Zona N":[{"valvula":true}]}
void tb_enviar_valvula_zona(int zona, bool abierta);

// {"Zona N":[{"estado_riego":"regando"}]} y, si regado_l >= 0, también "regado_l":1.23
void tb_enviar_estado_zona(int zona, const char *estado, float regado_l);

// Telemetría propia de la centralita: {"estado":"regando Zona 1"}
void tb_enviar_estado_centralita(const char *estado);

// Pide a ThingsBoard que calcule el riego de varias zonas. Se envía a nombre de la
// CENTRALITA (no de cada zona), para no hacer que una zona parezca "activa":
//   v1/devices/me/attributes  {"solicitud_riego":3,"zonas":["Zona 1","Zona 2"]}
// zonas: bit i a 1 = pedir el cálculo de la zona i.
void tb_solicitar_riego(int numero, uint32_t zonas);
