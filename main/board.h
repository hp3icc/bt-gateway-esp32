/* Pines de cada placa. */
#pragma once
#include "driver/gpio.h"
#include "sdkconfig.h"

#if CONFIG_BOARD_ZUM
/* ZUM AMBE Server 0.3; pines segun github.com/tarxvftech/ZUM_AMBEServer */
#define BOARD "ZUM AMBE"
#define BUTTON GPIO_NUM_4                 /* boton AP */
#define BUTTON_NAME "AP"
#define LED GPIO_NUM_27
#define NET_LED GPIO_NUM_33
#define AMBE_RX GPIO_NUM_16               /* del chip al ESP32 */
#define AMBE_TX GPIO_NUM_17
#define AMBE_RESET GPIO_NUM_21
#define SPI_MOSI GPIO_NUM_23
#define SPI_MISO GPIO_NUM_19
#define SPI_SCLK GPIO_NUM_18
#define ETH_CS GPIO_NUM_5                 /* W5500 */
#define ETH_RESET GPIO_NUM_12
#define OLED_SDA GPIO_NUM_25
#define OLED_SCL GPIO_NUM_26
#define SD_CS GPIO_NUM_32                 /* comparte el bus: en reposo */
#else
#define BOARD "DevKit V1"
#define BUTTON GPIO_NUM_0
#define BUTTON_NAME "BOOT"
#define LED GPIO_NUM_2
#endif
