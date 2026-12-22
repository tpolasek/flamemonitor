#ifndef FM_OTA_H
#define FM_OTA_H

#include <stdbool.h>

#include "esp_err.h"

/* Serves one endpoint, POST /ota, that takes a whole new firmware over the LAN, writes
 * it into the app slot that is not running and reboots into it. That is what makes the
 * USB port optional: the device only needs to be on the network.
 *
 * The transfer is plain HTTP, so the POST has to carry FM_OTA_TOKEN in an X-OTA-Token
 * header when one is configured. It runs in the HTTP server's own task, so the render
 * loop and the alarm carry on while the bytes land; the loop only asks ota_busy() so it
 * can hold the idle doze - which would take WiFi down mid upload - off until it is done.
 *
 * A dozing device cannot be updated at all, because the doze takes the radio down. Tap
 * the panel to wake it first. */

/* Brings the endpoint up. Safe to call again: the link going down for a doze can take
 * the listening socket with it, so the resume path calls it once the station is back. */
esp_err_t ota_start(void);

/* True while an upload is in flight. */
bool ota_busy(void);

/* Call once the app has been running long enough to be trusted. Under
 * BOOTLOADER_APP_ROLLBACK a freshly uploaded app boots as "pending verify" and is
 * replaced by the previous one if the device resets first, so a bad upload costs a
 * reboot rather than the device. Cheap enough to call every frame. */
void ota_mark_valid(void);

#endif /* FM_OTA_H */
