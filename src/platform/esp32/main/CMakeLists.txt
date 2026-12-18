# Only this directory is device specific: core/, gfx/ and ui/ are the same files the
# desktop build compiles. sensor_sweep.c is the simulated flue standing in for the
# MAX6675 until the thermocouple is wired; core/idle.c stays out until the deep sleep
# path is wired (see platform/power.h).
idf_component_register(
    SRCS
        "main.c"
        "ili9341.c"
        "../../../core/temp_filter.c"
        "../../../core/rate_est.c"
        "../../../core/history.c"
        "../../../core/zone.c"
        "../../../core/engine.c"
        "../../../gfx/gfx.c"
        "../../../gfx/font.c"
        "../../../ui/dashboard.c"
        "../../../ui/flame.c"
        "../../../platform/sensor_sweep.c"
    INCLUDE_DIRS "../../../"
    PRIV_REQUIRES esp_driver_gpio esp_driver_spi esp_timer
)
