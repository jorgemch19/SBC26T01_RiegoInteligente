// Datos inventados de las zonas (hasta que lleguen los esclavos por ESP-NOW).
#pragma once

// Zonas que se simulan (1 y 2). No puede ser mayor que MAX_ZONAS (protocolo.h):
// una zona fuera de rango aparecería en ThingsBoard como "Zona ?".
#define DATOS_FALSOS_ZONAS 2

// Genera una medida inventada de temperatura (ºC) y humedad del suelo (%) de una zona.
void datos_falsos_generar(int zona, float *temperatura, float *humedad_suelo);
