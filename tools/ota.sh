#!/bin/sh
# Push a freshly built firmware to the device over the LAN, so it never needs a machine
# on its USB port. The device has to be awake: it drops WiFi whenever it dozes, so if the
# panel is dark tap it first.
#
#   tools/ota.sh                     # build, then push to $FIREMONITOR_HOST or .183
#   tools/ota.sh 192.168.1.183       # build, then push to that address
#   tools/ota.sh --no-build 192.168.1.183
#
# Set FIREMONITOR_TOKEN if FM_OTA_TOKEN is configured on the device.
set -e
cd "$(dirname "$0")/.."

HOST=""
BUILD=1
for arg in "$@"; do
    case "$arg" in
        --no-build) BUILD=0 ;;
        -h|--help)
            sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'
            exit 0 ;;
        *) HOST="$arg" ;;
    esac
done
HOST="${HOST:-${FIREMONITOR_HOST:-192.168.1.183}}"

if [ "$BUILD" = 1 ]; then
    . "$HOME/esp/esp-idf/export.sh" >/dev/null
    (cd src/platform/esp32 && idf.py -B ../../build/esp32 build)
fi

BIN=src/build/esp32/firemonitor.bin
[ -f "$BIN" ] || { echo "no $BIN - build first, or pass --no-build after a build" >&2; exit 1; }

echo "pushing $BIN ($(wc -c < "$BIN") bytes) to $HOST"
# --max-time covers a slow laptop and a megabyte over WiFi: the device reboots as soon as
# it has the lot, which kills the connection, so a clean end is not guaranteed
curl -sS -f --max-time 180 -X POST \
     ${FIREMONITOR_TOKEN:+-H "X-OTA-Token: $FIREMONITOR_TOKEN"} \
     --data-binary @"$BIN" "http://$HOST/ota"
echo

# It reboots into the new slot as soon as it has the lot, so wait for the endpoint to
# answer again: a GET is refused with 405, which is proof the server is back.
printf 'waiting for it to come back '
waited=0
while [ "$waited" -lt 45 ]; do
    code=$(curl -s -o /dev/null -w '%{http_code}' -m 2 "http://$HOST/ota" 2>/dev/null || true)
    if [ "$code" = "405" ]; then
        echo " up."
        echo "it keeps the new firmware after one heartbeat (10 s); a reset before then"
        echo "rolls back to the previous slot."
        exit 0
    fi
    printf '.'
    sleep 1
    waited=$((waited + 1))
done
echo
echo "no answer after ${waited}s. If the panel is dark the device is dozing, and a"
echo "dozing device drops WiFi - tap the panel to wake it and push again." >&2
exit 1
