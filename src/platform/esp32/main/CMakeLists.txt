# Only this directory is device specific: core/, gfx/ and ui/ are the same files the
# desktop build compiles. max6675.c is the sensor behind sensor_driver_t, xpt2046.c the
# panel behind touch_driver_t, audio.c the speaker behind audio_driver_t, and power.c
# parks the chip between idle polls (see core/idle.h and platform/power.h), and ota.c
# serves the endpoint a new firmware is pushed to.
idf_component_register(
    SRCS
        "main.c"
        "ili9341.c"
        "max6675.c"
        "xpt2046.c"
        "audio.c"
        "power.c"
        "net.c"
        "ota.c"
        "../../../core/temp_filter.c"
        "../../../core/rate_est.c"
        "../../../core/history.c"
        "../../../core/zone.c"
        "../../../core/engine.c"
        "../../../core/idle.c"
        "../../../core/tap.c"
        "../../../core/alarm.c"
        "../../../core/blank.c"
        "../../../gfx/gfx.c"
        "../../../gfx/font.c"
        "../../../ui/dashboard.c"
        "../../../ui/flame.c"
        "../../../ui/gauge.c"
    INCLUDE_DIRS "../../../"
    PRIV_REQUIRES esp_driver_gpio esp_driver_spi esp_driver_ledc esp_timer esp_wifi esp_event esp_netif nvs_flash esp_http_server app_update
)
