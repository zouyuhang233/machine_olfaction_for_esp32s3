idf_component_register(
    SRCS "src/scd41.c"
    INCLUDE_DIRS "include"
    REQUIRES bsp i2c_bus esp_timer
)
