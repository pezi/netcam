// --------------------------------------------------------------------------
// tripod_buttons.ino
//
// Two hardware buttons for NetCam's Tripod Mode, with the same meaning as the
// keys of the infrared remote (tripod_ir_remote):
//   NEXT   button -> preview: GET /photo  take a photo, show it for review
//                    review:  GET /next   keep it, back to the preview
//   DELETE button -> GET /delete          delete the photo shown for review
// So NEXT, NEXT, NEXT ... shoots and keeps photo after photo, and DELETE
// throws away the one on screen. The links need no login and only act while
// the Tripod screen is open on the phone.
//
// Copy config.example.h to config.h and fill in Wi-Fi and server address.
//
// Status LED:
//   on              connecting to Wi-Fi
//   one short blink request succeeded
//   two blinks      Tripod screen not open on the phone (409 tripod_inactive)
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

namespace {

constexpr uint32_t kDebounceMs = 30;
constexpr uint32_t kHttpTimeoutMs = 10000;
constexpr uint32_t kWifiRetryMs = 10000;

/// A push button wired from its pin to GND, debounced in software.
struct Button {
  const uint8_t pin;
  bool stableLevel = HIGH;
  bool lastReading = HIGH;
  uint32_t changedAt = 0;

  explicit Button(uint8_t pin) : pin(pin) {}

  void begin() { pinMode(pin, INPUT_PULLUP); }

  /// True once per press, after the level has been stable for kDebounceMs.
  bool pressed() {
    const bool reading = digitalRead(pin);
    const uint32_t now = millis();
    if (reading != lastReading) {
      lastReading = reading;
      changedAt = now;
    }
    if (now - changedAt < kDebounceMs || reading == stableLevel) return false;
    stableLevel = reading;
    return stableLevel == LOW;
  }
};

Button deleteButton(PIN_BUTTON_DELETE);
Button nextButton(PIN_BUTTON_NEXT);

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

/// NEXT button: takes a photo from the preview, keeps the shown photo from the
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

}  // namespace

void setup() {
  Serial.begin(115200);
  if (PIN_STATUS_LED >= 0) pinMode(PIN_STATUS_LED, OUTPUT);
  setLed(false);
  deleteButton.begin();
  nextButton.begin();

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  connectWifi();
  Serial.printf("Ready: DELETE on GPIO %d, NEXT on GPIO %d\n",
                PIN_BUTTON_DELETE, PIN_BUTTON_NEXT);
}

void loop() {
  // A request blocks the loop; presses during it are not queued.
  if (deleteButton.pressed()) callTripod("/delete");
  if (nextButton.pressed()) photoOrNext();
  delay(5);
}
