// Hora local por SNTP (zona horaria de España).
#pragma once
#include <stdbool.h>

// Pide la hora a Internet (espera hasta 15 s). Devuelve true si la hora es válida.
bool hora_iniciar(void);

// true si la hora ya es válida (SNTP la ha puesto alguna vez desde el arranque)
bool hora_sincronizada(void);
