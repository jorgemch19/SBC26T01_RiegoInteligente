cmake_minimum_required(VERSION 3.16)
# Carpeta compartida con el otro proyecto (protocolo.h)
set(EXTRA_COMPONENT_DIRS "../comun")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esclavo)
