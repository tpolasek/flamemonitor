# Only this directory is device specific: core/, gfx/ and ui/ are the same files the
# desktop build compiles. max6675.c is the sensor behind sensor_driver_t; core/idle.c
# stays out until the deep sleep path is wired (see platform/power.h).
idf_component_register(
    SRCS
        "main.c"
        "ili9341.c"
        "max6675.c"
        "net.c"
        "../../../core/temp_filter.c"
        "../../../core/rate_est.c"
        "../../../core/history.c"
        "../../../core/zone.c"
        "../../../core/engine.c"
        "../../../gfx/gfx.c"
        "../../../gfx/font.c"
        "../../../ui/dashboard.c"
        "../../../ui/flame.c"
    INCLUDE_DIRS "../../../"
    PRIV_REQUIRES esp_driver_gpio esp_driver_spi esp_timer esp_wifi esp_event esp_netif nvs_flash
)
