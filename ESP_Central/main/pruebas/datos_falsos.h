// Datos inventados de las zonas (hasta que lleguen los esclavos por ESP-NOW).
#pragma once

// Zonas que se simulan (1, 2 y 3). La 3 sirve para probar que una zona nueva aparece sola.
#define DATOS_FALSOS_ZONAS 3

// Genera una medida inventada de temperatura (ºC) y humedad del suelo (%) de una zona.
void datos_falsos_generar(int zona, float *temperatura, float *humedad_suelo);
