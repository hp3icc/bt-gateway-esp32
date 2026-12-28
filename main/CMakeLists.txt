set(srcs "main.c" "bt.c" "audio.c")
if(CONFIG_BOARD_ZUM)
    list(APPEND srcs "voice_ambe.c" "dv3k.c" "net.c")
else()
    list(APPEND srcs "voice_pcm.c")
endif()
idf_component_register(SRCS ${srcs} INCLUDE_DIRS "."
                       PRIV_REQUIRES bt nvs_flash driver esp_timer esp_app_format
                                     esp_eth esp_netif esp_event lwip)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Wno-unused-parameter)
