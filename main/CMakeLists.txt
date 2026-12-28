set(srcs "main.c" "audio.c")
if(CONFIG_SIMULATOR)
    list(APPEND srcs "bt_sim.c")
else()
    list(APPEND srcs "bt.c")
endif()
if(CONFIG_BOARD_ZUM)
    list(APPEND srcs "voice_ambe.c" "dv3k.c" "net.c" "link.c" "settings.c"
                     "store.c" "web.c" "dmr_frames.c" "ysf_frames.c"
                     "ambe_bits.c" "screen.c" "oled.c")
    set(embed "index.html")
else()
    list(APPEND srcs "voice_pcm.c")
endif()
idf_component_register(SRCS ${srcs} INCLUDE_DIRS "."
                       EMBED_TXTFILES ${embed}
                       PRIV_REQUIRES bt nvs_flash driver esp_timer esp_app_format
                                     esp_eth esp_netif esp_event lwip
                                     esp_http_server json mbedtls)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Wno-unused-parameter
                       -Wno-missing-field-initializers)
if(NOT CONFIG_SIMULATOR)
    # para saber que el telefono borro la placa: ver bt.c
    target_link_libraries(${COMPONENT_LIB} INTERFACE
                          "-Wl,--wrap=btsnd_hcic_io_cap_req_neg_reply")
endif()
