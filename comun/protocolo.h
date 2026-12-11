// Definiciones COMPARTIDAS entre el nodo central y los esclavos.
// Si cambias algo aquí, recompila y flashea los dos proyectos.
#pragma once

#include <stdint.h>
#include <stddef.h>

#define MAX_NODOS      2    // nodos válidos: 1..MAX_NODOS
#define MAX_LECTURAS   10   // máximo de lecturas por paquete

// MAC fija del central (unicast: primer byte par). Todos los esclavos mandan a ella.
#define MAC_CENTRAL_INIT  {0x02, 0x00, 0x00, 0x00, 0x00, 0x01}

// Una lectura de los sensores
typedef struct __attribute__((packed)) {
    float temperatura;     // °C (NAN si falló el DHT11)
    float humedad_suelo;   // % (0 seco - 100 mojado, NAN si falló)
} lectura_t;

// Esclavo -> Central: todas las lecturas de un ciclo de despertar
typedef struct __attribute__((packed)) {
    uint8_t   id_nodo;                    // número de nodo (1, 2)
    uint32_t  ciclo;                      // identifica el ciclo (para confirmar y evitar duplicados)
    uint8_t   n_lecturas;                 // lecturas válidas en el array
    uint16_t  intervalo_ms;               // tiempo entre lecturas (para reconstruir la hora)
    lectura_t lecturas[MAX_LECTURAS];
} paquete_datos_t;

// Central -> Esclavo: confirmación de que el paquete se ha recibido
typedef struct __attribute__((packed)) {
    uint8_t  id_nodo;
    uint32_t ciclo;
} paquete_ack_t;

// Se envían solo los bytes realmente usados
#define TAM_CABECERA_DATOS    offsetof(paquete_datos_t, lecturas)
#define TAM_PAQUETE_DATOS(n)  (TAM_CABECERA_DATOS + (size_t)(n) * sizeof(lectura_t))
