// Datos inventados de las zonas (hasta que lleguen los esclavos por ESP-NOW).
#include <stdint.h>
#include "esp_random.h"
#include "datos_falsos.h"

static float s_humedad[DATOS_FALSOS_ZONAS] = { 60.0f, 40.0f, 50.0f };        // humedad inicial
static const float TEMP_BASE[DATOS_FALSOS_ZONAS] = { 18.0f, 21.0f, 24.0f };   // la 3 está más al sol

// Número aleatorio entre -a y +a
static float aleatorio(float a)
{
    return ((float)esp_random() / (float)UINT32_MAX * 2.0f - 1.0f) * a;
}

void datos_falsos_generar(int zona, float *temperatura, float *humedad_suelo)
{
    *temperatura = TEMP_BASE[zona] + aleatorio(2.0f);
    // El suelo se va secando; cuando baja del 20 % "llueve" y vuelve al 80 %
    s_humedad[zona] -= 1.0f + aleatorio(0.5f);
    if (s_humedad[zona] < 20.0f) s_humedad[zona] = 80.0f;
    *humedad_suelo = s_humedad[zona];
}
