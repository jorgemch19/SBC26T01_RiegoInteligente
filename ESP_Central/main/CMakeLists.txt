# Centralita: una carpeta por tarea del proyecto.
# INCLUDE_DIRS incluye todas las carpetas, así los #include "x.h" no cambian.
idf_component_register(SRCS "main.c"
                            "zonas.c"
                            "red/wifi_sta.c"
                            "red/portal_wifi.c"
                            "red/hora.c"
                            "espnow/espnow_nodos.c"
                            "thingsboard/tb_gateway.c"
                            "riego/riego.c"
                            "riego/lluvia.c"
                            "riego/valvula.c"
                            "pruebas/datos_falsos.c"
                            "ota/ota.c"
                            "ota/ota_tb.c"
                            "ota/ota_github.c"
                    INCLUDE_DIRS "." "red" "espnow" "thingsboard" "riego" "pruebas" "ota"
                    PRIV_REQUIRES esp_wifi
                                  esp_http_server
                                  lwip
                                  esp_netif
                                  esp_event
                                  nvs_flash
                                  mqtt
                                  json
                                  driver
                                  esp_adc
                                  esp_timer
                                  comun
                                  app_update
                                  esp_app_format
                                  esp_http_client
                                  esp-tls
                                  mbedtls
                    EMBED_TXTFILES "red/portal.html"
                    )

target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-format-truncation -Wno-stringop-truncation)
