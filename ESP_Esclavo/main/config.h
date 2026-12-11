// Configuración del nodo esclavo
#pragma once

#include "sdkconfig.h"
#include "driver/gpio.h"

// Los valores que cambian de un esclavo a otro (ID, tiempos, calibración) se
// configuran en menuconfig -> "Nodo esclavo". Aquí solo se les da un nombre corto
// para usarlos en el código. NO cambiar los números aquí: hazlo en menuconfig.

// ---------- Identidad ----------
#define ID_NODO               CONFIG_NODO_ID

// ------ Radiod --------
#define CANAL_WIFI            1
#define CANAL_MIN             1
#define CANAL_MAX             13      // 13 en España/Europa
#define SCAN_ACK_MS           300     // espera de confirmación en cada canal durante la búsqueda

// ---------- Ciclo de trabajo ----------
#define SLEEP_S               CONFIG_NODO_SLEEP_S
#define NUM_LECTURAS          CONFIG_NODO_NUM_LECTURAS
#define VENTANA_LECTURA_MS    CONFIG_NODO_VENTANA_LECTURA_MS

// ---------- Confirmación del central ----------
#define REINTENTO_MS          CONFIG_NODO_REINTENTO_MS
#if CONFIG_NODO_WOKWI
#define MAX_ACTIVO_MS         5000    // Wokwi: no hay central, a los 5 s se rinde y duerme
#else
#define MAX_ACTIVO_MS         CONFIG_NODO_MAX_ACTIVO_MS   // 0 = esperar hasta que confirme
#endif

// ---------- Pines (según la placa elegida con idf.py set-target) ----------
// El sensor de suelo tiene que ir a un pin del ADC1 (el ADC2 no funciona con WiFi).
#if CONFIG_IDF_TARGET_ESP32C3
// ESP32-C3 Super Mini (placa de pruebas): ADC1 = GPIO0-4
#define PIN_DHT11             GPIO_NUM_4   // DATA del DHT11
#define PIN_SUELO             GPIO_NUM_0   // salida analógica del sensor de suelo (ADC1)
#define PIN_SUELO_VCC         GPIO_NUM_3   // alimenta el sensor de suelo solo al medir
#else
// ESP32 normal (placa final y Wokwi): ADC1 = GPIO32-39
#define PIN_DHT11             GPIO_NUM_4   // DATA del DHT11
#define PIN_SUELO             GPIO_NUM_34  // salida analógica del sensor de suelo (ADC1)
#define PIN_SUELO_VCC         GPIO_NUM_27  // alimenta el sensor de suelo solo al medir
#endif

#define SUELO_ESTABILIZAR_MS  100     // espera tras encender el sensor, antes de leer

// ---------- Calibración del sensor de suelo (valores ADC crudos, 0-4095) ----------
#define ADC_SECO              CONFIG_NODO_ADC_SECO
#define ADC_MOJADO            CONFIG_NODO_ADC_MOJADO
