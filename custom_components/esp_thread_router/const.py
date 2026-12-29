# SPDX-License-Identifier: MPL-2.0
"""Constants."""

from datetime import timedelta

DOMAIN = "esp_thread_router"
PRODUCT = "esp-thread-router"
MANUFACTURER = "ESP Thread Router project"
UPDATE_INTERVAL = timedelta(seconds=30)

# A router in the Wi-Fi network has no mode in its entry: entries from before USB mode stay valid.
CONF_MODE = "mode"
MODE_WIFI = "wifi"
MODE_USB = "usb"

# Home Assistant's "OpenThread Border Router" app and integration.
OTBR_APP_SLUG = "core_openthread_border_router"
OTBR_DOMAIN = "otbr"
OTBR_REST_PORT = 8081

# The project's web page: web installer and the list of newest versions.
WEB_PAGE = "https://ctandi.github.io/esp32-c6-thread-router/"
VERSIONS_URL = WEB_PAGE + "versions.json"
