#include "platform/esp32/main/net.h"

#include <stdio.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "mqtt_client.h"
#include "nvs_flash.h"

#include "sdkconfig.h"

static const char *TAG = "net";

static esp_mqtt_client_handle_t mqtt;
static bool wifi_started;
static bool suspending;
static bool mqtt_created;
static bool mqtt_running;
static bool mqtt_online;
static char topic_temperature[64];
static char topic_discovery[96];

/* Home Assistant style discovery, which is what Gladys's MQTT service listens for
 * under homeassistant/#: it maps device_class "temperature" to a decimal temperature
 * feature and the unit to Celsius, and keys the device on device.identifiers[0].
 * Retained, so a Gladys restart re-discovers the device without a reboot here. */
static void mqtt_announce(void)
{
    char payload[320];
    int n = snprintf(payload, sizeof payload,
                     "{\"name\":\"Flue temperature\",\"unique_id\":\"%s_temperature\","
                     "\"state_topic\":\"%s\",\"unit_of_measurement\":\"\xc2\xb0" "C\","
                     "\"device_class\":\"temperature\","
                     "\"device\":{\"identifiers\":[\"%s\"],\"name\":\"Flue monitor\","
                     "\"manufacturer\":\"flamemonitor\","
                     "\"model\":\"ESP32-2432S028R + MAX6675\"}}",
                     CONFIG_FM_MQTT_TOPIC_PREFIX, topic_temperature, CONFIG_FM_MQTT_TOPIC_PREFIX);
    esp_mqtt_client_publish(mqtt, topic_discovery, payload, n, 1, 1);
}

static void mqtt_event(void *args, esp_event_base_t base, int32_t id, void *data)
{
    (void)args;
    (void)base;
    (void)data;
    switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED:
        mqtt_online = true;
        ESP_LOGI(TAG, "mqtt connected to %s, publishing to %s", CONFIG_FM_MQTT_URI,
                 topic_temperature);
        mqtt_announce();
        break;
    case MQTT_EVENT_DISCONNECTED:
        if (mqtt_online) ESP_LOGW(TAG, "mqtt disconnected, reconnecting");
        mqtt_online = false;
        break;
    case MQTT_EVENT_ERROR:
        ESP_LOGW(TAG, "mqtt error");
        break;
    default:
        break;
    }
}

/* The client keeps retrying the broker by itself; it only needs starting once, after
 * the station has an address. A resume after a doze lands here again with the client
 * stopped, and start picks it back up. */
static void mqtt_start(void)
{
    if (mqtt_running) return;
    if (!mqtt_created) {
        mqtt_created = true;
        const esp_mqtt_client_config_t cfg = {
            .broker.address.uri = CONFIG_FM_MQTT_URI,
            .credentials.username = CONFIG_FM_MQTT_USERNAME,
            .credentials.authentication.password = CONFIG_FM_MQTT_PASSWORD,
            .network.reconnect_timeout_ms = 5000,
        };
        mqtt = esp_mqtt_client_init(&cfg);
        ESP_ERROR_CHECK(esp_mqtt_client_register_event(mqtt, ESP_EVENT_ANY_ID, mqtt_event, NULL));
    }
    ESP_ERROR_CHECK(esp_mqtt_client_start(mqtt));
    mqtt_running = true;
}

static void wifi_event(void *args, esp_event_base_t base, int32_t id, void *data)
{
    (void)args;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        /* the disconnect that esp_wifi_stop() raises is the doze's own doing */
        if (suspending) return;
        const wifi_event_sta_disconnected_t *e = data;
        /* an absent AP takes seconds per attempt, so this paces itself */
        ESP_LOGW(TAG, "wifi lost the ap (reason %d), retrying", e->reason);
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = data;
        ESP_LOGI(TAG, "wifi up, " IPSTR, IP2STR(&e->ip_info.ip));
        mqtt_start();
    }
}

esp_err_t net_start(void)
{
    snprintf(topic_temperature, sizeof topic_temperature, "%s/temperature",
             CONFIG_FM_MQTT_TOPIC_PREFIX);
    snprintf(topic_discovery, sizeof topic_discovery, "homeassistant/sensor/%s/temperature/config",
             CONFIG_FM_MQTT_TOPIC_PREFIX);
    if (CONFIG_FM_WIFI_SSID[0] == '\0') {
        ESP_LOGW(TAG, "no wifi ssid configured, running offline");
        return ESP_OK;
    }

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                                         wifi_event, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                         wifi_event, NULL, NULL));

    wifi_config_t sta = {0};
    snprintf((char *)sta.sta.ssid, sizeof sta.sta.ssid, "%s", CONFIG_FM_WIFI_SSID);
    snprintf((char *)sta.sta.password, sizeof sta.sta.password, "%s", CONFIG_FM_WIFI_PASSWORD);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
    ESP_ERROR_CHECK(esp_wifi_start());
    wifi_started = true;
    ESP_LOGI(TAG, "wifi sta connecting to %s", CONFIG_FM_WIFI_SSID);
    return ESP_OK;
}

/* Light sleep powers the radio down and no connection survives it, so a doze stops
 * both halves of the link rather than let them find out. A poll that finds the flue
 * still cold goes straight back to sleep without them. */
void net_suspend(void)
{
    mqtt_online = false;
    if (mqtt_running) {
        esp_err_t err = esp_mqtt_client_stop(mqtt);
        if (err != ESP_OK) ESP_LOGW(TAG, "mqtt stop: %s", esp_err_to_name(err));
        mqtt_running = false;
    }
    if (wifi_started) {
        suspending = true;
        ESP_ERROR_CHECK(esp_wifi_stop());
        ESP_LOGI(TAG, "link down for the doze");
    }
}

/* Brings the station back; the connect and the MQTT client follow from the events. */
void net_resume(void)
{
    if (!wifi_started) return;
    suspending = false;
    ESP_ERROR_CHECK(esp_wifi_start());
}

bool net_mqtt_online(void)
{
    return mqtt_online;
}

bool net_publish_temperature(float celsius)
{
    if (!mqtt_online) return false;
    char payload[16];
    int n = snprintf(payload, sizeof payload, "%.2f", celsius);
    /* retained, so a device created on the far side shows a value at once */
    return esp_mqtt_client_publish(mqtt, topic_temperature, payload, n, 1, 1) >= 0;
}

void net_status(char *buf, size_t cap)
{
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        snprintf(buf, cap, "wifi %d dBm, mqtt %s", ap.rssi, mqtt_online ? "up" : "down");
    } else {
        snprintf(buf, cap, "wifi down, mqtt %s", mqtt_online ? "up" : "down");
    }
}
