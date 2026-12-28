idf_component_register(SRCS "main.c" "bt.c" "audio.c" INCLUDE_DIRS "."
                       PRIV_REQUIRES bt nvs_flash driver esp_timer esp_app_format)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Wno-unused-parameter)
