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

![Nodo Central](docs/img/nodo_central.png)

![Nodo Esclavo](docs/img/nodo_esclavo.png)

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
| Portal Wi-Fi | tras 5 fallos o sin red guardada | [Kconfig centralita](ESP_Central/main/Kconfig.projbuild) |
| OTA: comprobación en GitHub | cada 60 min | [Kconfig centralita](ESP_Central/main/Kconfig.projbuild) |
| OTA: validación del firmware (rollback) | 120 s | [Kconfig centralita](ESP_Central/main/Kconfig.projbuild) |
| Particiones OTA | `ota_0`, `ota_1` (2 MB cada una) | [partitions.csv](ESP_Central/partitions.csv) |

## 6. Diseño electrónico y conexiones

### 6.1. Circuito esquemático

#### Centralita

![Esquema de conexiones de la centralita](docs/img/esquema-centralita.png)

#### Esclavo

![Esquema de conexiones del esclavo](docs/img/esquema-esclavo.png)

**Herramienta:** Cirkit Designer IDE

La centralita controla la válvula motorizada mediante un relé: el ESP32 activa el relé desde el GPIO25 y el relé conmuta los 12 V de una fuente externa. Los 12 V están separados de la alimentación del ESP32. Los sensores analógicos (lluvia en la centralita y humedad del suelo en el esclavo) van al GPIO34, del ADC1, porque el ADC2 no funciona con el Wi-Fi activo, y se alimentan desde un GPIO solo mientras se mide, para reducir la corrosión y el consumo. El DHT11 del esclavo se lee por el GPIO4.

### 6.2. Pinout de conexiones

#### Centralita

| Pin ESP32 | Componente | Pin periférico | Señal / función |
| --- | --- | --- | --- |
| GPIO25 | Relé DFR0017 | Señal (IN) | Abrir / cerrar la válvula de la zona 1 |
| 5V (VIN) | Relé DFR0017 | VCC | Alimentación del relé |
| GPIO26 | Sensor de lluvia X157 | VCC | Alimentación solo durante la medida (evita la corrosión) |
| GPIO34 (ADC1) | Sensor de lluvia X157 | AO | Lectura analógica de la lluvia |
| GND | Relé y sensor de lluvia | GND | Masa común |

#### Válvula (circuito de 12 V)

| Origen | Destino | Señal / función |
| --- | --- | --- |
| Fuente +12 V | COM del relé | Alimentación de la válvula |
| NO del relé | Cable azul de la válvula | Relé activado: abre |
| NC del relé | Cable rojo de la válvula | Relé en reposo: cierra |
| Fuente −12 V | Cable amarillo de la válvula | Común (no conectado a la masa del ESP32) |

#### Esclavo

| Pin ESP32 | Componente | Pin periférico | Señal / función |
| --- | --- | --- | --- |
| GPIO4 | DHT11 Grove | SIG | Temperatura (protocolo de un hilo) |
| 3V3 | DHT11 Grove | VCC | Alimentación |
| GPIO27 | Sensor de suelo X106 | VCC | Alimentación solo durante la medida |
| GPIO34 (ADC1) | Sensor de suelo X106 | AOUT | Humedad del suelo (analógica) |
| GND | DHT11 y sensor de suelo | GND | Masa común |

## 7. Casos de uso y vídeos demostrativos

**[Vídeo general del proyecto (UPM SharePoint)](https://upm365-my.sharepoint.com/:v:/g/personal/jorge_moya_alumnos_upm_es/IQAwkQCbIIQwRryjIyTbPvI4Ad9gzDA_l-xj7wKLguWk83E?e=iawiyI)**

| ID | Caso de uso | Acción del usuario o evento | Resultado esperado | Vídeo (MM:SS) | Evidencia visual |
| --- | --- | --- | --- | :---: | --- |
| CU-01 | Configurar el Wi-Fi de la centralita | Sin red guardada o tras 5 fallos, conectarse al punto de acceso del portal e introducir la red | La red se guarda en NVS y la centralita se conecta | 0:44 | [Portal Wi-Fi](docs/img/portal.png) |
| CU-02 | Medir y enviar los datos de una zona | El esclavo despierta y toma 10 lecturas de temperatura y humedad del suelo | La centralita confirma (ACK), sube la media a ThingsBoard y el esclavo vuelve a deep sleep | 2:16 | |
| CU-03 | Consultar el estado de las zonas | Abrir el dashboard y seleccionar una zona | Se ven los valores actuales e históricos, el estado de las válvulas y la lluvia | 1:30 | [Dashboard](docs/img/thingsboard.png) |
| CU-04 | Calcular el riego | Pulsar 'Calcular riego ahora' o cumplirse el intervalo programado | ThingsBoard calcula ET₀, f(humedad) y los litros de cada zona y los envía a la centralita | 2:44 | [Cadena de reglas](docs/img/reglas-calculo-riego.png) |
| CU-05 | Regar automáticamente | La centralita recibe `riego_litros` | Abre la válvula de la zona el tiempo calculado y la cierra al terminar | — | |
| CU-06 | Pausar el riego por lluvia | Se moja el sensor de lluvia durante el riego | Se cierra la válvula, salta la alarma 'Lluvia' con aviso por Telegram y, al secarse, se recalcula y se riega lo que falte | — | |
| CU-07 | Regar a mano | Botón del dashboard o comando `/regar <zona> <litros>` en Telegram | La centralita abre la válvula de esa zona para los litros pedidos | 3:10 | [Telegram](docs/img/telegram.png) |
| CU-08 | Consultar una zona por Telegram | Enviar `/estado <zona>` | El bot responde con los últimos datos de la zona | 3:40 | [Telegram](docs/img/telegram.png) |
| CU-09 | Avisar de una zona inactiva | Un esclavo deja de enviar datos durante 2 min | Salta la alarma 'Zona inactiva' y llega un aviso por Telegram | 1:56 | [Cadena de avisos](docs/img/reglas-telegram-avisos.png) |
| CU-10 | Actualizar el firmware (OTA) | Publicar una versión nueva en ThingsBoard o en GitHub | La centralita la descarga, comprueba el SHA-256 y reinicia con ella cuando no hay válvulas abiertas | — | |
| CU-11 | Ahorrar energía | El esclavo termina su envío | Pasa 60 s en deep sleep con los sensores sin alimentación | 2:26 | |

## 8. EVIDENCIAS sobre implementación de los retos de la asignatura

**Sí** significa que la funcionalidad está implementada; **No*** indica que no forma parte del proyecto.

| Funcionalidad | ¿Implementado? | Descripción / evidencia |
| --- | :---: | --- |
| Sensores | Sí | Temperatura (DHT11), humedad del suelo (capacitivo) y lluvia (CU-02, CU-06) |
| Actuadores | Sí | Válvula motorizada de 12 V controlada con un relé (CU-05, CU-07) |
| Plataforma IoT | Sí | ThingsBoard (autoalojado en una VPS) mediante MQTT, con la centralita como gateway: cada zona es un dispositivo (CU-02, CU-03) |
| ↳ Paneles de monitorización de datos | Sí | Dashboard con tabla de zonas, gráficas, estado de válvulas y lluvia, y botones de control (CU-03, CU-07) |
| ↳ Alarmas y reglas | Sí | Cadena de reglas que calcula el riego (ET₀ de Hargreaves-Samani) y alarmas de lluvia, zona inactiva y falta de datos (CU-04, CU-06, CU-09) |
| Punto de acceso para configurar Wi-Fi y/u otros parámetros | Sí | Portal web en modo SoftAP para introducir la red Wi-Fi, que se guarda en NVS (CU-01) |
| Telegram unidireccional | Sí | Avisos automáticos de lluvia y de zona inactiva (CU-06, CU-09) |
| Telegram bidireccional | Sí | Comandos `/estado <zona>` y `/regar <zona> <litros>` (CU-07, CU-08) |
| Bluetooth | No* | No se utiliza; la comunicación entre nodos es por ESP-NOW |
| Actualización remota de firmware (OTA) | Sí | Desde ThingsBoard o desde GitHub, con particiones y rollback (CU-10) |
| Estrategias de ahorro de consumo | Sí | Deep sleep del esclavo, radio apagada al medir y sensores alimentados solo durante la medida (CU-11) |

### 8.0. Trazabilidad de los retos en el código fuente

| Funcionalidad | Implementación | Evidencia |
| --- | --- | --- |
| Sensores | [DHT11](ESP_Esclavo/main/sensores/dht11.c), [humedad del suelo](ESP_Esclavo/main/sensores/suelo.c), [lluvia](ESP_Central/main/riego/lluvia.c) | CU-02, CU-06 |
| Actuadores | [válvulas](ESP_Central/main/riego/valvula.c), [cola de riego](ESP_Central/main/riego/riego.c) | CU-05, CU-07 |
| Red ESP-NOW | [radio del esclavo](ESP_Esclavo/main/radio/radio.c), [recepción en la centralita](ESP_Central/main/espnow/espnow_nodos.c), [protocolo](comun/protocolo.h) | CU-02 |
| IoT | [gateway MQTT](ESP_Central/main/thingsboard/tb_gateway.c), [zonas](ESP_Central/main/zonas.c) | CU-02, CU-03 |
| Paneles y reglas | Configuración de ThingsBoard: [exportaciones JSON](thingsboard/) | CU-03, CU-04, CU-09 |
| Access Point | [portal](ESP_Central/main/red/portal_wifi.c), [formulario](ESP_Central/main/red/portal.html), [Wi-Fi y NVS](ESP_Central/main/red/wifi_sta.c) | CU-01 |
| Telegram uni/bidireccional | Cadenas de reglas de ThingsBoard: [exportaciones JSON](thingsboard/) | CU-06, CU-07, CU-08 |
| OTA | [escritura y rollback](ESP_Central/main/ota/ota.c), [ThingsBoard](ESP_Central/main/ota/ota_tb.c), [GitHub](ESP_Central/main/ota/ota_github.c), [particiones](ESP_Central/partitions.csv), [manifiesto](ESP_Central/tools/generar_manifiesto.py) | CU-10 |
| Bajo consumo | [ciclo del esclavo](ESP_Esclavo/main/main.c), [deep sleep](ESP_Esclavo/main/sueno/sueno.c) | CU-11 |

### 8.1. Punto de acceso y configuración

![Portal de configuración Wi-Fi](docs/img/portal.png)

Si la centralita no tiene ninguna red guardada, o falla 5 veces seguidas al conectarse nada más arrancar, abre un punto de acceso propio con un portal web. Desde el móvil se introduce el nombre y la contraseña de la red; la centralita la prueba y, si conecta, la guarda en NVS y cierra el portal.

### 8.2. Plataforma IoT: paneles y reglas

![Dashboard de ThingsBoard](docs/img/thingsboard.png)

La centralita publica en ThingsBoard por MQTT usando la API de gateway, de modo que cada zona aparece como un dispositivo independiente. El dashboard muestra la tabla de zonas, una gráfica para observar la temperatura y la humedad del suelo, el estado de las válvulas y del sensor de lluvia, y las alarmas. También permite cambiar parámetros de cada zona (Kc, área) y enviar órdenes a la centralita: calcular el riego, regar, abrir unos segundos o cerrar.

La cadena de reglas 'Cálculo de riego' calcula, para cada zona, la ET₀ de Hargreaves-Samani a partir de la temperatura máxima, mínima y media de las últimas 24 h y de la radiación extraterrestre (Ra). La corrige con el coeficiente del cultivo (Kc) y con un factor de humedad del suelo f(h), que vale 1 por debajo del 30 % y 0 por encima del 70 %, y devuelve a la centralita los litros a regar.

Para el cálculo de la ET₀ se ha seguido la forma simplificada de la fórmula de Hargreaves-Samani, ET₀ = 0,0023 * Ra * (Tmed + 17,8) * √(Tmax − Tmin), tal como se describe en [Cálculo de la Evapotranspiración Potencial mediante la fórmula de Hargreaves](https://hidrologia.usal.es/practicas/ET/ET_Hargreaves.pdf). De ese documento se ha tomado también la tabla mensual de radiación extraterrestre (Ra), expresada en mm/día, para la latitud 40° N (Madrid). Los valores del coeficiente de cultivo (Kc) de cada zona se han obtenido de las tablas de [Evapotranspiración del cultivo (Estudio FAO Riego y Drenaje 56)](https://www.fao.org/4/x0490s/x0490s.pdf).

[Ver captura de la cadena de reglas 'Cálculo de riego'](docs/img/reglas-calculo-riego.png).

### 8.3. Telegram

Las cadenas de reglas de ThingsBoard envían avisos al bot cuando salta una alarma de lluvia o de zona inactiva. El bot también acepta órdenes: `/estado <zona>` devuelve los últimos datos de la zona y `/regar <zona> <litros>` manda regar esa zona.

- [Ver captura de la cadena de reglas de avisos](docs/img/reglas-telegram-avisos.png)
- [Ver captura de la cadena de reglas de órdenes](docs/img/reglas-telegram-ordenes.png)
- [Ver captura de una conversación con el bot](docs/img/telegram.png)

### 8.4. Actualización remota del firmware (OTA)

La centralita puede actualizar su firmware sin conexión física, por dos vías: ThingsBoard o un repositorio privado de GitHub.

| Característica | Implementación |
| --- | --- |
| Plataforma de alojamiento del binario | ThingsBoard (paquetes OTA) y GitHub (repositorio privado) |
| URL o repositorio del firmware | Carpeta de GitHub configurada en menuconfig (`central.json` + `central.bin`) |
| Protocolo de descarga | MQTT por bloques de 4 KB (ThingsBoard) y HTTPS con token de solo lectura (GitHub) |
| Actualización automática periódica | Sí (GitHub) |
| Frecuencia u horario de comprobación | 2 min después de arrancar y luego cada 60 min |
| Actualización automática por evento | Sí: al asignar un firmware nuevo al dispositivo en ThingsBoard |
| Actualización manual por el usuario | Sí |
| Mecanismo de activación manual | ThingsBoard: asignar el paquete o enviar el RPC `ota_github` |
| Control de versiones | Versión semántica (`PROJECT_VER`); desde GitHub solo se instalan versiones más nuevas |

**Política de actualización:**

- La imagen se escribe en la partición OTA que no está en uso (`ota_0` / `ota_1`).
- Antes de activarla se comprueba el tamaño, el SHA-256 y que sea del mismo proyecto.
- Si hay una válvula abierta, la centralita espera a que termine el riego antes de reiniciar.
- El firmware nuevo tiene 120 s para conectar con ThingsBoard; si no lo consigue, el bootloader vuelve a la versión anterior (rollback).
- Si la descarga desde GitHub se corta, se reanuda desde el último byte recibido.

- [Implementación de la actualización OTA](ESP_Central/main/ota/)
- [Ver captura del log de la actualización por GitHub](docs/img/ota-github-log.png)

### 8.5. Política de ahorro energético

La centralita está siempre alimentada (en la caseta de riego), así que el ahorro se centra en los esclavos, que en un sistema real irían con batería. Cada esclavo pasa la mayor parte del tiempo en *deep sleep* (60 s por ciclo). Al despertar, toma 10 lecturas en 15 s con la radio todavía apagada, y solo entonces enciende la radio para enviarlas todas juntas en un único paquete ESP-NOW. Tras recibir la confirmación de la centralita, o pasados como máximo 60 s sin ella, apaga la radio y vuelve a dormir. El sensor de humedad del suelo se alimenta desde un GPIO solo durante la medida y queda sin alimentación durante el sueño. Además, el esclavo recuerda en la memoria RTC el canal de la centralita, para no tener que buscarlo en cada ciclo.

## 9. Limitaciones y aspectos de mejora

| Limitación / mejora | Impacto | Mejora propuesta |
| --- | --- | --- |
| Prototipo con un solo esclavo y una válvula real (máximo 2 zonas en el código) | No demuestra el funcionamiento con muchas zonas | Aumentar el número de esclavos y de válvulas |
| Topología en estrella: cada esclavo debe llegar directamente a la centralita | En parcelas muy grandes, las zonas lejanas podrían quedar fuera del rango de ESP-NOW | Reenvío multisalto entre nodos esclavos mediante repetidores |
| Ra tomada de una tabla mensual fija para 40° N | El cálculo pierde precisión en otras latitudes | Calcular Ra a partir de la latitud y del día del año |
| Caudal fijo (20 ml/s) para convertir litros en segundos | Los litros regados son una estimación | Añadir un caudalímetro y cerrar la válvula por volumen |
| Intervalo de cálculo de riego de 5 min, pensado para las pruebas | En el sistema real habría que regar una vez al día | Programar el cálculo al amanecer |
| OTA solo en la centralita | Los esclavos se actualizarían por USB | OTA de los esclavos a través de la centralita |
| Alimentación de los esclavos | El esclavo se ha alimentado con una batería portátil | Alimentación de los esclavos con pequeño panel solar |

## 10. Coste y dedicación reales

### 10.1. Coste en materiales

| Componente | Cantidad | Origen | Coste unitario real (€) | Importe pagado (€) | Reposición estimada (€) |
| --- | ---: | --- | ---: | ---: | ---: |
| ESP32-DEV-38P | 2 | Inventario SBC y Personal | 20,28 | 10,14 | 40,56 |
| Sensor DHT11 Grove | 1 | Inventario SBC | 5,46 | 0,00 | 5,46 |
| Sensor de humedad de suelo X106 | 1 | Personal | 8,48 | 8,48 | 8,48 |
| Sensor de lluvia X157 | 1 | Personal | 7,45 | 7,45 | 7,45 |
| Válvula motorizada FIT0617 | 1 | Inventario SBC | 27,79 | 0,00 | 27,79 |
| Relé DFR0017 | 1 | Inventario SBC | 2,89 | 0,00 | 2,89 |
| Protoboard | 2 | Inventario SBC | 9,99 | 0,00 | 19,98 |
| Cables Dupont (paquete de 65) | 1 | Inventario SBC y Personal | 5,98 | 0,00 | 5,98 |
| Fuente de alimentación de laboratorio | 1 | Laboratorio | ND | 0,00 | ND |
| **Total** | | | | **26,07** | **118,59** |

Origen: 'Personal' si es de alguien del grupo o 'Inventario SBC' si es del departamento.

### 10.2. Horas de trabajo reales (horas-persona)

| Actividad | Jorge Moya | Christian Cabañero | Javier López Peinado | Adrián Gómez García | Total (h) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Diseño y selección de hardware | 5 | 10 | 8 | 10 | 33 |
| Firmware del esclavo (sensores, ESP-NOW, deep sleep) | 2 | 5 | 5 | 9 | 21 |
| Firmware de la centralita (riego, válvula, lluvia, portal) | 8 | 2 | 2 | 8 | 20 |
| ThingsBoard (MQTT, cálculo del riego, dashboard) | 13 | 3 | 3 | 3 | 22 |
| Telegram | 4 | 2 | 1 | 6 | 13 |
| Actualización OTA | 2 | 1 | 5 | 6 | 14 |
| Montaje y pruebas | 12 | 12 | 12 | 12 | 48 |
| Documentación, vídeo y presentación | 10 | 3 | 3 | 3 | 19 |
| **Total** | **56** | **38** | **39** | **57** | **190** |

## 11. Especificar versiones de software y librería utilizadas

### 11.1. Entorno de desarrollo

| Herramienta | Versión | Uso |
| --- | --- | --- |
| ESP-IDF | v5.5.5 | Framework del firmware de la centralita y del esclavo |
| Visual Studio Code + extensión ESP-IDF | - | Edición, compilación, grabación y monitor serie |
| ThingsBoard | 4.4.2 | Plataforma IoT: dispositivos, cadenas de reglas, dashboard y OTA |
| Telegram Bot API | - | Avisos y órdenes desde el móvil |

### 11.2. Componentes de ESP-IDF utilizados

No se usan librerías externas ni componentes del ESP Component Manager: todo el firmware se apoya en los componentes que incluye ESP-IDF.

| Componente | Uso | Centralita | Esclavo |
| --- | --- | :---: | :---: |
| FreeRTOS | Tareas, colas, semáforos y grupos de eventos | ✔ | ✔ |
| `esp_wifi`, `esp_netif`, `esp_event` | Wi-Fi en modo estación y punto de acceso del portal | ✔ | ✔ |
| `esp_now` | Comunicación entre esclavos y centralita (Long Range) | ✔ | ✔ |
| `nvs_flash` | Red Wi-Fi guardada y configuración de las zonas | ✔ | ✔ |
| `driver` (GPIO) | Relé de la válvula y alimentación de los sensores | ✔ | ✔ |
| `esp_adc` (`adc_oneshot`) | Lectura del sensor de lluvia y de humedad del suelo | ✔ | ✔ |
| `esp_timer`, `esp_rom_sys` | Tiempos del riego y temporización del protocolo del DHT11 | ✔ | ✔ |
| `esp_sleep` | Deep sleep entre medidas | | ✔ |
| `mqtt` (ESP-MQTT) | Conexión con ThingsBoard como gateway | ✔ | |
| `esp_http_server` + lwIP (sockets) | Portal Wi-Fi y DNS cautivo | ✔ | |
| `esp_http_client` + `esp_crt_bundle` | Descarga HTTPS del firmware desde GitHub | ✔ | |
| `app_update` (`esp_ota_ops`) | Particiones OTA, validación y rollback | ✔ | |
| `mbedtls` | Comprobación SHA-256 del firmware | ✔ | |
| `esp_netif_sntp` | Hora real (SNTP) para el riego programado y la OTA | ✔ | |
