// Zonas de riego. NO hay una lista fija: una zona "existe" cuando su esclavo
// envía datos por primera vez. Se recuerdan en NVS para no olvidarlas al reiniciar.
//
// Cada zona se identifica con un índice 0..MAX_ZONAS-1 (índice = id del esclavo - 1)
// y en ThingsBoard es un dispositivo llamado "Zona <id>" (perfil "zona").
#pragma once
#include <stdbool.h>
#include "protocolo.h"

#define MAX_ZONAS  MAX_NODOS   // máximo de zonas (lo marca el protocolo con los esclavos)

// Carga de la NVS las zonas conocidas. Llamar después de nvs_flash_init().
void zonas_iniciar(void);

// Apunta la zona como conocida (y la guarda en NVS).
// Devuelve true si es NUEVA (hay que darla de alta en ThingsBoard).
bool zonas_registrar(int zona);

// true si la zona ya se ha visto alguna vez
bool zonas_conocida(int zona);

// Nombre de la zona en ThingsBoard: "Zona 1", "Zona 2"...
const char *zonas_nombre(int zona);

// "habilitada" la decide una persona en ThingsBoard (atributo compartido de la zona).
// Una zona nueva empieza DESHABILITADA: se mide y se ve, pero no se riega
// ni se pide su cálculo hasta que alguien la configure y la habilite.
bool zonas_habilitada(int zona);

// Cambia "habilitada" (y lo guarda en NVS). Devuelve true si ha cambiado.
bool zonas_set_habilitada(int zona, bool habilitada);

// Índice de una zona CONOCIDA a partir de su nombre ("Zona 3" -> 2), o -1
int zonas_buscar(const char *nombre);
