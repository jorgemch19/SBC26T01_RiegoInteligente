#!/usr/bin/env python3
"""Crea central.json (el manifiesto que lee la OTA de GitHub) a partir del firmware compilado.

Uso, desde la carpeta del proyecto, tras `idf.py build`:
    python tools/generar_manifiesto.py                     # lee build/Master-ThingsBoard.bin
    python tools/generar_manifiesto.py ruta/al/firmware.bin
Deja en la carpeta `ota_publicar/` los dos archivos que hay que subir a GitHub:
    central.bin  y  central.json
La versión sale del propio .bin (la PROJECT_VER del CMakeLists.txt), así que no se puede olvidar.
"""
import hashlib
import json
import os
import shutil
import struct
import sys

ruta = sys.argv[1] if len(sys.argv) > 1 else os.path.join("build", "Master-ThingsBoard.bin")
if not os.path.isfile(ruta):
    sys.exit(f"No encuentro {ruta}. Compila antes con `idf.py build`.")

datos = open(ruta, "rb").read()

# El descriptor de la aplicación (esp_app_desc_t) empieza en el byte 32 + 8 de la cabecera
# de segmento = 0x20; empieza con la palabra mágica 0xABCD5432.
inicio = 24 + 8
magia, = struct.unpack_from("<I", datos, inicio)
if magia != 0xABCD5432:
    sys.exit("El archivo no parece un firmware de ESP-IDF (falta el descriptor de aplicación).")
version = datos[inicio + 16: inicio + 48].split(b"\0")[0].decode()
proyecto = datos[inicio + 48: inicio + 80].split(b"\0")[0].decode()

salida = "ota_publicar"
os.makedirs(salida, exist_ok=True)
shutil.copyfile(ruta, os.path.join(salida, "central.bin"))
manifiesto = {
    "version": version,
    "archivo": "central.bin",
    "sha256": hashlib.sha256(datos).hexdigest(),
    "size": len(datos),
}
with open(os.path.join(salida, "central.json"), "w") as f:
    json.dump(manifiesto, f, indent=2)
    f.write("\n")

print(f"Proyecto {proyecto}, versión {version}, {len(datos)} bytes")
print(f"sha256 {manifiesto['sha256']}")
print(f"Sube a GitHub el contenido de {salida}/ (central.bin y central.json)")
