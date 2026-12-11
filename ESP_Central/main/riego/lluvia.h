// Sensor de lluvia medido por pulsos (para no sulfatar las pistas metálicas).
#pragma once
#include <stdbool.h>

// Prepara los pines y arranca la tarea que mide el sensor cada pocos segundos.
void lluvia_iniciar(void);

// true si ahora mismo se detecta lluvia
bool lluvia_detectada(void);
