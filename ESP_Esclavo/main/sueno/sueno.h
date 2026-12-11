// Deep sleep del esclavo y contador de ciclos (sobrevive al sueño).
#pragma once

#include <stdbool.h>
#include <stdint.h>

// Devuelve el número del ciclo actual. Llamar UNA vez al despertar.
// En el primer arranque empieza en un valor aleatorio, para que la centralita
// no confunda un reinicio del esclavo con un paquete repetido.
uint32_t sueno_nuevo_ciclo(void);

// true si venimos de un deep sleep (timer); false si es un arranque en frío.
bool sueno_desperto_por_timer(void);

// Entra en deep sleep durante 'segundos'. No vuelve: al despertar se
// ejecuta app_main() desde el principio (la RAM normal se pierde).
void sueno_dormir(uint32_t segundos);
