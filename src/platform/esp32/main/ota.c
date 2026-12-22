#include "platform/esp32/main/ota.h"

#include <string.h>

#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "sdkconfig.h"

/* Long enough for the response to leave before the socket dies with the chip. */
#define REBOOT_DELAY_MS 1000u

static const char *TAG = "ota";

static httpd_handle_t server;
static volatile bool uploading;

/* One upload at a time, so a single static receive buffer serves every request without
 * putting kilobytes on the HTTP server task's stack. */
static char rx[2048];

static bool token_ok(httpd_req_t *req)
{
    if (CONFIG_FM_OTA_TOKEN[0] == '\0') return true;
    char got[64];
    if (httpd_req_get_hdr_value_str(req, "X-OTA-Token", got, sizeof got) != ESP_OK) {
        return false;
    }
    return strcmp(got, CONFIG_FM_OTA_TOKEN) == 0;
}

static esp_err_t handle_ota(httpd_req_t *req)
{
    if (!token_ok(req)) {
        ESP_LOGW(TAG, "turned away an upload without the token");
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "X-OTA-Token");
        return ESP_ERR_NOT_ALLOWED;
    }
    if (uploading) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "upload in progress");
        return ESP_ERR_INVALID_STATE;
    }

    const esp_partition_t *target = esp_ota_get_next_update_partition(NULL);
    if (!target) {
        ESP_LOGE(TAG, "no app slot to update into");
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no ota partition");
        return ESP_ERR_NOT_FOUND;
    }
    /* Under rollback a freshly uploaded app may not be updated again until it has
     * confirmed itself, and answering this request is that confirmation: it booted,
     * joined the network and is serving. Without this there is a ten second window
     * after every update in which a push is refused with
     * ESP_ERR_OTA_ROLLBACK_INVALID_STATE, which is exactly where a second push lands.
     * Confirming the running app also makes it the fallback the next boot rolls back
     * to, which it should be */
    ota_mark_valid();
    ESP_LOGI(TAG, "uploading %u bytes into %s", (unsigned)req->content_len, target->label);

    esp_ota_handle_t ota;
    esp_err_t err = esp_ota_begin(target, OTA_SIZE_UNKNOWN, &ota);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin: %s", esp_err_to_name(err));
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "begin");
        return err;
    }

    uploading = true;
    size_t left = req->content_len;
    while (left > 0) {
        int n = httpd_req_recv(req, rx, (left < sizeof rx) ? left : sizeof rx);
        if (n <= 0) {
            /* a client that vanished half way leaves the slot exactly as it was */
            err = ESP_ERR_INVALID_RESPONSE;
            break;
        }
        err = esp_ota_write(ota, rx, (size_t)n);
        if (err != ESP_OK) break;
        left -= (size_t)n;
    }
    uploading = false;

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "upload failed with %u bytes to go: %s", (unsigned)left,
                 esp_err_to_name(err));
        esp_ota_abort(ota);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "write");
        return err;
    }

    /* end() is what validates the image: a truncated or corrupt upload stops here and
     * the running firmware is untouched */
    err = esp_ota_end(ota);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_end: %s", esp_err_to_name(err));
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "image rejected");
        return err;
    }
    err = esp_ota_set_boot_partition(target);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "set_boot_partition: %s", esp_err_to_name(err));
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "boot slot");
        return err;
    }

    ESP_LOGI(TAG, "uploaded %u bytes into %s, rebooting", (unsigned)req->content_len,
             target->label);
    httpd_resp_sendstr(req, "ok, rebooting\n");
    vTaskDelay(pdMS_TO_TICKS(REBOOT_DELAY_MS));
    esp_restart();
    return ESP_OK;
}

static const httpd_uri_t OTA_URI = {
    .uri = "/ota",
    .method = HTTP_POST,
    .handler = handle_ota,
    .user_ctx = NULL,
};

esp_err_t ota_start(void)
{
    /* Safe to call again: taking the link down for a doze can take the listening socket
     * with it, so the resume path calls this once the station is back rather than
     * trusting the socket to have survived it */
    if (server) {
        httpd_stop(server);
        server = NULL;
    }

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    /* a firmware is megabytes and the client may stall: the default 5 s recv timeout
     * is tight for a laptop that is busy, so give it room */
    cfg.recv_wait_timeout = 15;
    cfg.send_wait_timeout = 15;

    httpd_handle_t started = NULL;
    esp_err_t err = httpd_start(&started, &cfg);
    if (err != ESP_OK) return err;
    err = httpd_register_uri_handler(started, &OTA_URI);
    if (err != ESP_OK) {
        httpd_stop(started);
        return err;
    }
    server = started;
    ESP_LOGI(TAG, "POST a firmware to http://<device>/ota%s",
             (CONFIG_FM_OTA_TOKEN[0] != '\0') ? " with an X-OTA-Token header" : "");
    return ESP_OK;
}

bool ota_busy(void)
{
    return uploading;
}

void ota_mark_valid(void)
{
    static bool done;
    if (done) return;
    done = true;

    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (!running || esp_ota_get_state_partition(running, &state) != ESP_OK) return;
    if (state != ESP_OTA_IMG_PENDING_VERIFY) return;

    esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "%s kept: the previous slot stays as the fallback", running->label);
    } else {
        ESP_LOGW(TAG, "could not confirm %s: %s", running->label, esp_err_to_name(err));
    }
}
