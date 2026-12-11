#pragma once
#include <stdbool.h>

void wifi_sta_conectar(void);

bool wifi_sta_probar(const char *ssid, const char *clave);
bool wifi_sta_probando(void);
bool wifi_sta_conectado(void);
const char *wifi_sta_ultimo_error(void);
