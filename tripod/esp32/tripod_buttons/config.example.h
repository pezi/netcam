// Copy this file to config.h and fill in your values.
// config.h is ignored by git, so your Wi-Fi password stays local.

#pragma once

// Wi-Fi the phone is connected to.
#define WIFI_SSID "my-network"
#define WIFI_PASSWORD "my-password"

// NetCam server address as shown on the phone's server screen, without a
// trailing slash. Plain HTTP is the app's default.
#define NETCAM_BASE_URL "http://192.168.1.50:8080"

// Pins. Each button connects its pin to GND; the internal pull-up is used,
// so no resistor is needed.
#define PIN_BUTTON_DELETE 25  // delete the shown photo
#define PIN_BUTTON_NEXT 26    // take a photo, or keep the shown one

// Status LED, -1 for none. GPIO 2 is the on-board LED of most ESP32 DevKits.
#define PIN_STATUS_LED 2

// Only for HTTPS: the content of the phone's /ca.crt. Download it once, check
// its SHA-256 fingerprint against the server screen, then paste it here and
// change NETCAM_BASE_URL to https://.
// #define NETCAM_CA_CERT \
//   "-----BEGIN CERTIFICATE-----\n" \
//   "...\n" \
//   "-----END CERTIFICATE-----\n"
