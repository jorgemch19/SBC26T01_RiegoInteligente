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

El objetivo es desarrollar un sistema que sea capaz de regar distintas zonas de cultivos según los valores medioambientales y las necesidades de cada cultivo. En cada zona se instalará una estación compuesta de un ESP32 (esclavo) con sensores de temperatura y humedad de suelo. Mediante ESP-NOW, cada zona (esclavo) se comunicará con el ESP32 central, que será el encargado de recibir los datos de cada zona, subir esos valores a un servidor con una plataforma IoT (ThingsBoard), recibir el riego necesario de cada zona y abrir la válvula de cada zona el tiempo necesario para que cada cultivo tenga un riego óptimo, pausando el riego si comienza a llover. Se calculará el riego de cada zona mediante la fórmula de evapotranspiración simplificada (Hargreaves-Samani) ajustada con el coeficiente de cada cultivo y la humedad del suelo. Además, desde el móvil se recibirán avisos por Telegram, se podrán consultar datos y enviar órdenes.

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

### 5.2. Diagrama de bloques internos (IBD)

### 5.3. Arquitectura lógica del firmware

### 5.4. Parámetros técnicos del firmware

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