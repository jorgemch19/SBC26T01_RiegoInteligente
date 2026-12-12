# Riego Inteligente a Gran Escala

**Proyecto para la asignatura de Sistemas Basados en Computadores (SBC) · Grado en Ingeniería de Computadores**  
ETSI Sistemas Informáticos · Universidad Politécnica de Madrid

## 1. Grupo: SBC26T01

| Miembro | Nombre y apellidos |
| --- | --- |
| 1 | Jorge Moya |
| 2 | Christian Cabañero |
| 3 | Javier López Peinado |
| 4 | Adrián Gómez García |

## 2. Objetivo del proyecto

El objetivo es desarrollar un sistema que sea capaz de regar distintas zonas de cultivos según los valores medioambientales y las necesidades de cada cultivo. En cada zona se instalará una estación compuesta de un ESP32 (esclavo) con sensores de temperatura y humedad de suelo. Mediante ESP-NOW Long Range, cada zona (esclavo) se comunicará con el ESP32 central, que será el encargado de recibir los datos de cada zona, subir esos valores a un servidor con una plataforma IoT (ThingsBoard), recibir el riego necesario de cada zona y abrir la válvula de cada zona el tiempo necesario para que cada cultivo tenga un riego óptimo, pausando el riego si comienza a llover. Se calculará el riego de cada zona mediante la fórmula de evapotranspiración simplificada (Hargreaves-Samani) ajustada con el coeficiente de cada cultivo y la humedad del suelo. Además, desde el móvil se recibirán avisos por Telegram, se podrán consultar datos y enviar órdenes.

## 3. Prototipo final

## 4. Lista de componentes (Bill of Materials, BOM)

| Componente / modelo | Fabricante | Ref. fabricante | Cantidad | Función | Proveedor |
| --- | --- | --- | ---: | --- | --- |
| ESP32-WROOM-32 (placa de desarrollo) | Seeit | ESP32-DEV-38P | 2 | Centralita y esclavo | [RS 286-3991](https://es.rs-online.com/web/p/kits-de-desarrollo-de-microcontroladores/2863991) |
| Sensor DHT11 Grove | Seeed Studio | 101020011 | 1 | Temperatura (esclavo) | [RS 174-3237](https://es.rs-online.com/web/p/kits-de-desarrollo-de-sensores/1743237) |
| Sensor de humedad de suelo capacitivo | Heevhas | X106 | 1 | Humedad del suelo (esclavo) | [Amazon](https://www.amazon.es/Heevhas-condensador-detecci%C3%B3n-Detector-jardines/dp/B0D8Q6PDXL) |
| Sensor de lluvia con comparador | Heevhas | X157 | 1 | Detectar lluvia (centralita) | [Amazon](https://www.amazon.es/Heevhas-Sensor-lluvia-Detector-humedad/dp/B0DQZJBP3G) |
| Válvula de bola motorizada DN20 | DFRobot | FIT0617 | 1 | Regar una zona | [Digikey 1738-FIT0617-ND](https://www.digikey.es/es/products/detail/dfrobot/FIT0617/10230100) |
| Relé Gravity 5 A | DFRobot | DFR0017 | 1 | Abrir y cerrar la válvula | [Digikey 1738-1077-ND](https://www.digikey.es/es/products/detail/dfrobot/DFR0017/6588499) |
| Protoboard | RS PRO | - | 2 | Montaje y conexiones | [RS 144-718](https://es.rs-online.com/web/p/placas-de-prueba/0144718) |
| Cables Dupont | RS PRO | - | varios | Conexiones | [RS 555-915](https://es.rs-online.com/web/p/cables-de-puente-para-placas-de-pruebas/0555915) |
| Fuente de alimentación de laboratorio (12 V DC) | - | - | 1 | Alimentar la válvula | Laboratorio |

## 5. Arquitectura del sistema (SysML)

### 5.1. Diagrama de definición de bloques (BDD)

![BDD del sistema](docs/img/bdd.png)

El sistema se compone de una centralita y de un esclavo por zona (uno en el prototipo). Ambos especializan un dispositivo ESP32 común. El esclavo añade los sensores de temperatura (DHT11) y de humedad del suelo, y la centralita, el relé con la válvula motorizada y el sensor de lluvia.

### 5.2. Diagrama de bloques internos (IBD)

![IBD del sistema](docs/img/ibd.png)

Topología en estrella sobre ESP-NOW Long Range. Cada esclavo toma 10 lecturas de temperatura y humedad del suelo, las envía juntas a la centralita y vuelve a deep sleep cuando recibe el ACK. La centralita calcula la media y la sube a ThingsBoard por MQTT en modo gateway, donde cada zona aparece como un dispositivo. ThingsBoard calcula los litros de riego de cada zona y los devuelve a la centralita. La centralita abre el relé y la válvula de esa zona el tiempo necesario y pausa el riego si el sensor de lluvia detecta agua. La configuración WiFi del ESP central se hace desde el portal (SoftAP) y el firmware se actualiza por OTA desde ThingsBoard o GitHub.

### 5.3. Arquitectura lógica del firmware

![Módulos del firmware](docs/img/firmware.png)

El firmware se divide en dos proyectos de ESP-IDF que comparten comun/protocolo.h, donde se define el formato de los paquetes y la MAC de la centralita. El esclavo sigue un ciclo lineal: toma las lecturas, las envía por ESP-NOW, espera la confirmación y vuelve a deep sleep, guardando el número de ciclo en la memoria RTC. La centralita se organiza en tres niveles: comunicaciones (espnow_nodos con los esclavos y tb_gateway con ThingsBoard), lógica de riego (riego y lluvia) y control del hardware (valvula y zonas, que guarda las zonas en NVS). Al arrancar, lo primero es dejar las válvulas cerradas. La OTA espera a que no haya ninguna válvula abierta antes de reiniciar y necesita la hora SNTP para validar la conexión HTTPS con GitHub.

### 5.4. Parámetros técnicos del firmware

| Parámetro | Valor configurado | Referencia |
| --- | --- | --- |
| ESP-IDF | 5.5.5 | - |
| Versión del firmware de la centralita | 1.0.0 | [CMakeLists.txt](ESP_Central/CMakeLists.txt) |
| Zonas máximas | 2 (una válvula por zona) | [protocolo.h](comun/protocolo.h), [valvula.h](ESP_Central/main/riego/valvula.h) |
| Radio esclavo ↔ centralita | ESP-NOW Long Range (250 kbps) | [espnow_nodos.c](ESP_Central/main/espnow/espnow_nodos.c) |
| Lecturas por ciclo | 10 en 15 s | [Kconfig esclavo](ESP_Esclavo/main/Kconfig.projbuild) |
| Deep sleep del esclavo | 60 s | [Kconfig esclavo](ESP_Esclavo/main/Kconfig.projbuild) |
| Espera máxima del ACK / reintento | 60 s / cada 3 s | [Kconfig esclavo](ESP_Esclavo/main/Kconfig.projbuild) |
| Calibración del sensor de suelo (ADC) | seco 2800 · mojado 1300 | [Kconfig esclavo](ESP_Esclavo/main/Kconfig.projbuild) |
| Medida de lluvia | cada 5 s · llueve < 3000 · seco > 3400 | [lluvia.c](ESP_Central/main/riego/lluvia.c) |
| Tiempo de válvula abierta | mín. 15 s · máx. 600 s | [Kconfig centralita](ESP_Central/main/Kconfig.projbuild) |
| Caudal | 20 ml/s | [Kconfig centralita](ESP_Central/main/Kconfig.projbuild) |
| Intervalo entre cálculos de riego (para la prueba) | 5 min | [Kconfig centralita](ESP_Central/main/Kconfig.projbuild) |
| Portal Wi-Fi | tras 5 fallos o botón GPIO 27 (3 s) | [Kconfig centralita](ESP_Central/main/Kconfig.projbuild) |
| OTA: comprobación en GitHub | cada 60 min | [Kconfig centralita](ESP_Central/main/Kconfig.projbuild) |
| OTA: validación del firmware (rollback) | 120 s | [Kconfig centralita](ESP_Central/main/Kconfig.projbuild) |
| Particiones OTA | `ota_0`, `ota_1` (2 MB cada una) | [partitions.csv](ESP_Central/partitions.csv) |

## 6. Diseño electrónico y conexiones

### 6.1. Circuito esquemático

### 6.2. Pinout de conexiones

## 7. Casos de uso y vídeos demostrativos

## 8. EVIDENCIAS sobre implementación de los retos de la asignatura

### 8.0. Trazabilidad de los retos en el código fuente

### 8.1. Punto de acceso y configuración

### 8.2. Plataforma IoT: paneles y reglas

### 8.3. Telegram

### 8.4. Actualización remota del firmware (OTA)

### 8.5. Política de ahorro energéticos

## 9. Limitaciones y aspectos de mejora

## 10. Coste y dedicación reales

### 10.1. Coste en materiales

### 10.2. Horas de trabajo reales (horas-persona)

## 11. Especificar versiones de software y librería utilizadas