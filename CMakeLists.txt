cmake_minimum_required(VERSION 3.16)
set(PROJECT_VER "1.0.0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# solo lo que hace falta: compila mucho antes
set(COMPONENTS main)
project(bt-gateway-esp32)
