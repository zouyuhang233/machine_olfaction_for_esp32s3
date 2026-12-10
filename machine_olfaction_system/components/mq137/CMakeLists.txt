idf_component_register(
    SRCS "src/mq137.c"
    INCLUDE_DIRS "include"
    REQUIRES bsp i2c_bus esp_timer
)
