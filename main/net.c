#include "net.h"

#include <string.h>

#include "board.h"
#include "driver/spi_master.h"
#include "esp_eth.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"

static const char *TAG = "red";

static volatile bool link_up, has_ip;
static char address[16];
static volatile int round_trip = -1;      /* ms; -1: sin respuesta */

static void on_link(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (id == ETHERNET_EVENT_CONNECTED) {
        link_up = true;
        ESP_LOGI(TAG, "cable conectado");
    } else if (id == ETHERNET_EVENT_DISCONNECTED) {
        if (link_up) {
            ESP_LOGW(TAG, "cable desconectado");
        }
        link_up = has_ip = false;
    }
}

static void on_ip(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    const ip_event_got_ip_t *e = data;
    esp_ip4addr_ntoa(&e->ip_info.ip, address, sizeof(address));
    has_ip = true;
    ESP_LOGI(TAG, "direccion %s", address);
}

/* Pregunta la hora: UDP de ida y vuelta por Internet, como DMR y YSF */
static int ask_time(void)
{
    struct addrinfo hint = {.ai_family = AF_INET, .ai_socktype = SOCK_DGRAM};
    struct addrinfo *found = NULL;
    uint8_t packet[48] = {0x23};          /* NTP version 4, cliente */
    int result = -1;
    if (getaddrinfo("pool.ntp.org", "123", &hint, &found) || !found) {
        return -1;
    }
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s >= 0) {
        struct timeval limit = {.tv_sec = 2};
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
        int64_t t0 = esp_timer_get_time();
        sendto(s, packet, sizeof(packet), 0, found->ai_addr, found->ai_addrlen);
        if (recv(s, packet, sizeof(packet), 0) == (int)sizeof(packet)) {
            result = (esp_timer_get_time() - t0) / 1000;
        }
        close(s);
    }
    freeaddrinfo(found);
    return result;
}

static void probe(void *arg)
{
    for (;;) {
        if (!has_ip) {
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }
        round_trip = ask_time();
        if (round_trip >= 0) {
            ESP_LOGI(TAG, "Internet contesta por UDP en %d ms", round_trip);
        } else {
            ESP_LOGW(TAG, "Internet no contesta por UDP");
        }
        vTaskDelay(pdMS_TO_TICKS(round_trip >= 0 ? 120000 : 15000));
    }
}

bool net_up(void)
{
    return has_ip;
}

void net_status(void)
{
    if (has_ip) {
        ESP_LOGI(TAG, "direccion %s, Internet %s", address,
                 round_trip >= 0 ? "bien" : "SIN RESPUESTA");
    } else {
        ESP_LOGW(TAG, "%s", link_up ? "cable conectado, sin direccion"
                                    : "sin cable de red");
    }
}

void net_start(void)
{
    /* la SD comparte el bus: que no conteste */
    gpio_config_t sd = {.pin_bit_mask = 1ULL << SD_CS, .mode = GPIO_MODE_OUTPUT};
    gpio_config(&sd);
    gpio_set_level(SD_CS, 1);

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    spi_bus_config_t bus = {.mosi_io_num = SPI_MOSI, .miso_io_num = SPI_MISO,
                            .sclk_io_num = SPI_SCLK, .quadwp_io_num = -1,
                            .quadhd_io_num = -1};
    ESP_ERROR_CHECK(spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO));

    spi_device_interface_config_t device = {
        .mode = 0, .clock_speed_hz = 20 * 1000 * 1000,
        .spics_io_num = ETH_CS, .queue_size = 20};
    eth_w5500_config_t w5500 = ETH_W5500_DEFAULT_CONFIG(SPI3_HOST, &device);
    w5500.int_gpio_num = -1;              /* no se conoce ese pin: se consulta */
    w5500.poll_period_ms = 5;
    eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
    eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();
    phy_config.phy_addr = 1;
    phy_config.reset_gpio_num = ETH_RESET;
    esp_eth_config_t config = ETH_DEFAULT_CONFIG(
        esp_eth_mac_new_w5500(&w5500, &mac_config),
        esp_eth_phy_new_w5500(&phy_config));
    esp_eth_handle_t eth = NULL;
    if (esp_eth_driver_install(&config, &eth) != ESP_OK) {
        ESP_LOGE(TAG, "el W5500 no contesta");
        return;
    }
    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_ETH));
    ESP_ERROR_CHECK(esp_eth_ioctl(eth, ETH_CMD_S_MAC_ADDR, mac));

    esp_netif_config_t netif_config = ESP_NETIF_DEFAULT_ETH();
    esp_netif_t *netif = esp_netif_new(&netif_config);
    ESP_ERROR_CHECK(esp_netif_set_hostname(netif, "bt-gateway-esp32"));
    ESP_ERROR_CHECK(esp_netif_attach(netif, esp_eth_new_netif_glue(eth)));
    ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID,
                                               on_link, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP,
                                               on_ip, NULL));
    ESP_ERROR_CHECK(esp_eth_start(eth));
    ESP_LOGI(TAG, "W5500 listo");
    xTaskCreatePinnedToCore(probe, "red", 4096, NULL, 4, NULL, 1);
}
