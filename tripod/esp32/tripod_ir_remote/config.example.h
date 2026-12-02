// Copy this file to config.h and fill in your values.
// config.h is ignored by git, so your Wi-Fi password stays local.

#pragma once

// Wi-Fi the phone is connected to.
#define WIFI_SSID "my-network"
#define WIFI_PASSWORD "my-password"

// NetCam server address as shown on the phone's server screen, without a
// trailing slash. Plain HTTP is the app's default.
#define NETCAM_BASE_URL "http://192.168.1.50:8080"

// Signal pin (yellow wire, SIG) of the Grove Infrared Receiver.
#define PIN_IR_RECEIVER 4

// Status LED, -1 for none. GPIO 2 is the on-board LED of most ESP32 DevKits.
#define PIN_STATUS_LED 2

// The remotes and their key codes are listed in the key table at the top of
// tripod_ir_remote.ino.

// Only for HTTPS: the content of the phone's /ca.crt. Download it once, check
// its SHA-256 fingerprint against the server screen, then paste it here and
// change NETCAM_BASE_URL to https://.
// #define NETCAM_CA_CERT \
//   "-----BEGIN CERTIFICATE-----\n" \
//   "...\n" \
//   "-----END CERTIFICATE-----\n"
