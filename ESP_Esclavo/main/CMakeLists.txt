# Esclavo: una carpeta por tarea del proyecto.
# INCLUDE_DIRS incluye todas las carpetas, así los #include "x.h" no cambian.
idf_component_register(SRCS "main.c"
                            "sensores/dht11.c"
                            "sensores/suelo.c"
                            "radio/radio.c"
                            "sueno/sueno.c"
                       INCLUDE_DIRS "." "sensores" "radio" "sueno"
                       REQUIRES driver esp_adc esp_timer esp_hw_support
                                esp_wifi esp_netif esp_event nvs_flash
                                comun)
