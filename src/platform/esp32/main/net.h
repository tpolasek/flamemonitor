#ifndef FM_NET_H
#define FM_NET_H

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

/* WiFi station plus an MQTT publisher. Nothing here blocks the render loop: bring up
 * is event driven and reconnects on its own, and the loop only asks whether the link
 * is up before it publishes. */
esp_err_t net_start(void);

/* Takes the link down for an idle doze and brings the station back afterwards; the
 * MQTT client follows the connect on its own. Nothing goes out in between. */
void net_suspend(void);
void net_resume(void);

/* Publish policy: a heartbeat every NET_PUBLISH_S, or sooner once the reading has
 * moved more than NET_PUBLISH_DELTA_C since the last send, but never more often than
 * NET_PUBLISH_MIN_MS so a fast ramp cannot flood the broker. */
#define NET_PUBLISH_S 15
#define NET_PUBLISH_DELTA_C 1.0f
#define NET_PUBLISH_MIN_MS 1000u

bool net_mqtt_online(void);

/* A plain number, which is what the MQTT device feature on the far side parses.
 * Returns false if the link is down and nothing went out. */
bool net_publish_temperature(float celsius);

/* Short human readable link state for the heartbeat, e.g. "wifi -52 dBm, mqtt up". */
void net_status(char *buf, size_t cap);

#endif /* FM_NET_H */
