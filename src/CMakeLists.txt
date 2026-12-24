FILE(GLOB_RECURSE app_sources ${CMAKE_SOURCE_DIR}/src/*.c)
idf_component_register(SRCS ${app_sources}
                       INCLUDE_DIRS "."
                       REQUIRES driver usb nvs_flash json esp_timer bt app_update esp_app_format mbedtls
                       EMBED_TXTFILES ${CMAKE_SOURCE_DIR}/data/recipes.json)
# Text is deliberately truncated to fit the 21-column display.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-format-truncation)
