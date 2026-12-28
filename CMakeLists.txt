cmake_minimum_required(VERSION 3.16)
set(PROJECT_VER "1.1.1")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# solo lo que hace falta: compila mucho antes
set(COMPONENTS main)
project(bt-gateway-esp32)
