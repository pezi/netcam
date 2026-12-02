// --------------------------------------------------------------------------
// tripod_ir_remote.ino
//
// Infrared remote for NetCam's Tripod Mode: a Grove Infrared Receiver on an
// ESP32 and any number of remotes, listed in the key table below. On each
// remote:
//   RIGHT key -> preview: GET /photo  take a photo, show it for review
//                review:  GET /next   keep it, back to the preview
//   LEFT  key -> GET /delete          delete the photo shown for review
// So RIGHT, RIGHT, RIGHT ... shoots and keeps photo after photo, and LEFT
// throws away the one on screen. The links need no login and only act while
// the Tripod screen is open on the phone.
//
// Copy config.example.h to config.h and fill in Wi-Fi and server address.
// Every key received is printed to the Serial Monitor (115200 baud), also
// keys of remotes that are not in the table, so the codes of your own remote
// can be read off and added as a row (see README.md).
//
// Needs the IRremote library by Armin Joachimsmeyer, 4.x.
//
// Status LED:
//   on               connecting to Wi-Fi
//   one short blink  request succeeded
//   two blinks       Tripod screen not open on the phone (409 tripod_inactive)
//   five fast blinks any other error (camera busy, network, server)
// --------------------------------------------------------------------------

#include <HTTPClient.h>
#include <WiFi.h>

#ifdef __has_include
#if !__has_include("config.h")
#error "Copy config.example.h to config.h and fill in your values."
#endif
#endif
#include "config.h"

#ifdef NETCAM_CA_CERT
#include <WiFiClientSecure.h>
#endif

#include <IRremote.hpp>

// ============================================================
//  KEY TABLE — one row per remote control
// ============================================================
//
// Older tools print a key as one 32-bit code, e.g. 0xDC2308F7. Such a code
// is address, inverted address, command, inverted command, each byte with
// its bits in reverse order. IRremote 4.x reports address and command
// separately and already bit-reversed:
//
//     0xDC2308F7 -> address 0xDC -> 0x3B, command 0x08 -> 0x10
//
// To add a remote, press its keys, read "address" and "command" from the
// Serial Monitor and add a row. A key the remote does not have, or that
// should do nothing, is -1. To swap the two keys of a remote, swap its two
// values.
struct Remote {
  const char* name;
  uint16_t address;
  int16_t left;   // delete the shown photo
  int16_t right;  // take a photo, or keep the shown one
};

const Remote kRemotes[] = {
    // 0xDC2308F7 left, 0xDC2348B7 right
    {"FriendlyARM", 0x3B, 0x10, 0x12},
    // 0x20DFE01F left, 0x20DF609F right
    {"LG TV", 0x04, 0x07, 0x06},
};

namespace {

constexpr uint32_t kHttpTimeoutMs = 10000;
constexpr uint32_t kWifiRetryMs = 10000;

void setLed(bool on) {
  if (PIN_STATUS_LED >= 0) digitalWrite(PIN_STATUS_LED, on ? HIGH : LOW);
}

void blink(int times, uint32_t onMs, uint32_t offMs) {
  for (int i = 0; i < times; i++) {
    setLed(true);
    delay(onMs);
    setLed(false);
    if (i + 1 < times) delay(offMs);
  }
}

/// Connects to Wi-Fi, retrying until it succeeds. The LED stays on meanwhile.
void connectWifi() {
  if (WiFi.status() == WL_CONNECTED) return;
  setLed(true);
  Serial.printf("Connecting to %s", WIFI_SSID);
  while (WiFi.status() != WL_CONNECTED) {
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    const uint32_t started = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - started < kWifiRetryMs) {
      delay(250);
      Serial.print('.');
    }
  }
  Serial.printf("\nConnected, IP %s\n", WiFi.localIP().toString().c_str());
  setLed(false);
}

/// Sends GET [path] to the NetCam server and stores the answer in [body].
/// Returns the HTTP status, or a value <= 0 when the request failed.
int httpGet(const char* path, String& body) {
  connectWifi();

  const String url = String(NETCAM_BASE_URL) + path;
  HTTPClient http;
  http.setTimeout(kHttpTimeoutMs);

#ifdef NETCAM_CA_CERT
  WiFiClientSecure client;
  client.setCACert(NETCAM_CA_CERT);
  const bool ok = http.begin(client, url);
#else
  const bool ok = http.begin(url);
#endif
  if (!ok) {
    Serial.printf("%s: invalid URL %s\n", path, url.c_str());
    return 0;
  }

  // Without this header the server answers browsers with a redirect.
  http.addHeader("Accept", "application/json");
  const int status = http.GET();

  if (status <= 0) {
    Serial.printf("%s: %s\n", path, HTTPClient::errorToString(status).c_str());
  } else {
    body = http.getString();
    Serial.printf("%s: %d %s\n", path, status, body.c_str());
  }
  http.end();
  return status;
}

/// Signals the outcome of a request on the LED.
void showResult(int status, const String& body) {
  if (status == 200) {
    blink(1, 150, 0);
  } else if (status == 409 && body.indexOf("tripod_inactive") >= 0) {
    blink(2, 300, 200);
  } else {
    blink(5, 80, 80);
  }
}

/// Sends GET [path] to the NetCam server and signals the outcome on the LED.
void callTripod(const char* path) {
  String body;
  const int status = httpGet(path, body);
  showResult(status, body);
}

/// Returns the top-level "state" value of a /remote/state answer, such as
/// "preview" or "review", or an empty string when there is none.
String stateOf(const String& body) {
  int at = body.indexOf("\"state\"");
  if (at < 0) return String();
  at = body.indexOf(':', at);
  if (at < 0) return String();
  const int open = body.indexOf('"', at);
  if (open < 0) return String();
  const int close = body.indexOf('"', open + 1);
  if (close < 0) return String();
  return body.substring(open + 1, close);
}

/// RIGHT key: takes a photo from the preview, keeps the shown photo from the
/// review step. Asks the phone which of the two it is showing first.
void photoOrNext() {
  String body;
  const int status = httpGet("/remote/state", body);
  if (status != 200) {
    showResult(status, body);
    return;
  }

  const String state = stateOf(body);
  if (state == "review") {
    callTripod("/next");
  } else if (state == "preview") {
    callTripod("/photo");
  } else if (state == "inactive") {
    blink(2, 300, 200);  // Tripod screen not open
  } else {
    blink(5, 80, 80);  // capturing: a photo is being taken right now
  }
}

/// True when [address] is the one of [remote]. Some remotes send the
/// address with its two bytes swapped, and extended NEC remotes carry a
/// second address byte, so all three forms match.
bool hasAddress(const Remote& remote, uint16_t address) {
  const uint16_t swapped =
      static_cast<uint16_t>((address << 8) | (address >> 8));
  return address == remote.address || swapped == remote.address ||
         (address & 0xFF) == remote.address;
}

/// Runs the action of a received key. Returns false for a key that is not
/// in the key table.
bool handleKey(const IRData& data) {
  for (const Remote& remote : kRemotes) {
    if (!hasAddress(remote, data.address)) continue;

    if (data.command == remote.left) {
      Serial.printf("%s: left\n", remote.name);
      callTripod("/delete");
      return true;
    }
    if (data.command == remote.right) {
      Serial.printf("%s: right\n", remote.name);
      photoOrNext();
      return true;
    }
  }
  return false;
}

}  // namespace

void setup() {
  Serial.begin(115200);
  if (PIN_STATUS_LED >= 0) pinMode(PIN_STATUS_LED, OUTPUT);
  setLed(false);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  connectWifi();

  IrReceiver.begin(PIN_IR_RECEIVER, DISABLE_LED_FEEDBACK);
  Serial.printf("Ready: IR receiver on GPIO %d\n", PIN_IR_RECEIVER);
  for (const Remote& remote : kRemotes) {
    Serial.printf("Remote %s: address 0x%02X, left 0x%02X, right 0x%02X\n",
                  remote.name, remote.address, remote.left, remote.right);
  }
}

void loop() {
  if (!IrReceiver.decode()) return;

  const IRData data = IrReceiver.decodedIRData;
  IrReceiver.resume();

  // A held key sends repeat frames; act once per press only.
  if (data.flags & (IRDATA_FLAGS_IS_REPEAT | IRDATA_FLAGS_IS_AUTO_REPEAT)) {
    return;
  }
  // Noise and unsupported remotes, such as air conditioners.
  if (data.protocol == UNKNOWN) return;

  Serial.print("Key: protocol ");
  Serial.print(getProtocolString(data.protocol));
  Serial.printf(" address 0x%04X command 0x%02X\n", data.address,
                data.command);
  if (!handleKey(data)) return;

  // Drop key presses that arrived while the request was running.
  if (IrReceiver.decode()) IrReceiver.resume();
}
