// Recepción de los nodos esclavos por ESP-NOW (Long Range).
#pragma once

// Inicia ESP-NOW. El WiFi ya debe estar iniciado y conectado al router.
// Los datos de cada zona se suben a ThingsBoard con tb_enviar_zona(),
// igual que los datos inventados de datos_falsos.c.
void espnow_nodos_iniciar(void);
