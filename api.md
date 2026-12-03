# Camera Control WebSocket API

Protocol version: **4**

The endpoint is `wss://PHONE_IP:PORT/ws`. It accepts UTF-8 JSON objects up to
64 KiB. The server sends a `hello` event first; clients must then authenticate
with the shared Web/API password. TLS verification must use the local CA shown
by the app.

```json
{"event":"hello","protocolVersion":4,"authenticationRequired":true}
```

```json
{"id":"auth-1","action":"authenticate","password":"…"}
```

Every response echoes `id` and contains either `{"ok":true,"result":{…}}` or
`{"ok":false,"error":{"code":"…","message":"…"}}`.

## Client implementations

Six clients in this repository speak the protocol described below. All of them
expose the same three commands — `status`, `capture`, and `time-lapse` — the
same connection flags, and the same reconnect and idempotency behavior, so a
script written against one translates directly to the others.

| Language | Directory | Library entry point | Transport |
| --- | --- | --- | --- |
| Python | [`python/`](python/README.md) | `camera_control.CameraControlClient` | `websockets` (sync) |
| Go | [`go/`](go/README.md) | `cameracontrol.Client` | `github.com/coder/websocket` |
| Rust | [`rust/`](rust/README.md) | `camera_control::Client` | `tokio-tungstenite` + rustls |
| Java | [`java/`](java/README.md) | `app.flutterdev.cameracontrol.CameraControlClient` | `java.net.http.WebSocket` |
| Node.js | [`node/`](node/README.md) | `CameraControlClient` | `ws` |
| Dart | [`dart/`](dart/README.md) | `CameraControlClient` | `dart:io` `WebSocket` |

Every client:

- refuses anything but a `wss://` URL, and trusts only the CA file it is given,
  never the platform root store;
- rejects a `hello` whose `protocolVersion` isn't 4, and rejects an
  authentication result that doesn't confirm the same version;
- reads the password from an environment variable (`CAMERA_CONTROL_PASSWORD`
  by default) so it never appears in process arguments;
- serializes requests over one connection, queues unsolicited events that
  arrive between a request and its response, and replays them to the next
  matching `waitForEvent`;
- retries idempotent actions across a dropped socket with bounded exponential
  backoff, and never retries `startCaptureSession` or the legacy `capture`;
- exposes the same three error kinds: a structured API error, a protocol error
  for malformed or unsupported messages, and a connection-interrupted error.

## Actions

| Action | Purpose |
| --- | --- |
| `status` | Camera capabilities, device health, reliability state, and latest capture session |
| `configure` | Select camera/resolution and apply supported controls |
| `capture` | Immediate, non-idempotent capture |
| `captureJob` | Idempotent event-driven capture using a stable `requestId` |
| `cancelCaptureJob` | Cancel a retained capture job |
| `startCaptureSession` | Start burst, delayed, interval, or time-lapse capture |
| `cancelCaptureSession` | Cancel a retained capture session |
| `startPreview` / `stopPreview` | Start or stop bounded JPEG preview events |

### Status

```json
{"id":"status-1","action":"status"}
```

The result includes `ready`, `busy`, `cameras`, `resolutions`, `capabilities`,
`controls`, `device`, `reliability`, and `captureSession`.

### Camera controls

`configure` takes a flat `controls` object. Every key is optional; a key that
is left out keeps its current value. The same object is accepted by
`captureJob` and `startCaptureSession`.

```json
{
  "id":"controls-1",
  "action":"configure",
  "camera":1,
  "controls":{
    "zoom":2.0,
    "focusMode":"locked",
    "focusPoint":{"x":0.5,"y":0.5},
    "exposureMode":"auto",
    "exposureOffset":-1.0,
    "exposurePoint":{"x":0.5,"y":0.5},
    "flash":"off",
    "jpegQuality":90,
    "rotation":0
  }
}
```

| Key | Value | Capability in `status` |
| --- | --- | --- |
| `zoom` | Number between `min` and `max` | `capabilities.zoom` |
| `focusMode` | `"auto"` or `"locked"` | `capabilities.focus.modes` |
| `focusPoint` | `{"x":0..1,"y":0..1}`, or `null` to reset | `capabilities.focus.pointSupported` |
| `exposureMode` | `"auto"` or `"locked"` | `capabilities.exposure.modes` |
| `exposureOffset` | Number in EV between `min` and `max` | `capabilities.exposure.offset` |
| `exposurePoint` | `{"x":0..1,"y":0..1}`, or `null` to reset | `capabilities.exposure.pointSupported` |
| `flash` | `"off"`, `"auto"`, `"always"` or `"torch"` | `capabilities.flash.modes` |
| `jpegQuality` | Integer from 1 to 100 | `capabilities.jpegQuality` |
| `rotation` | `0`, `90`, `180` or `270` | `capabilities.rotation` |

`status` reports the capabilities and the current values (`controls`) grouped
by topic, for example `controls.focus.mode`, but `configure` only accepts the
flat keys above: `{"focus":{"mode":"locked"}}` returns `invalid_control` with
`Unknown camera control: focus.` A value out of range also returns
`invalid_control`; a control the selected camera cannot apply returns
`control_not_supported`. Points are measured from the top-left corner of the
unrotated camera image. White balance is not available.

### Lens selection

A lens is selected with the `camera` number of `configure`, `captureJob` or
`startCaptureSession`. `status` lists the cameras:

```json
"cameras":[
  {"number":1,"name":"…","type":"back","lensType":"wide","sensorOrientation":90,"supportsFlash":true},
  {"number":2,"name":"…","type":"front","lensType":"wide","sensorOrientation":90,"supportsFlash":false},
  {"number":3,"name":"…","type":"back","lensType":"telephoto","sensorOrientation":90,"supportsFlash":true},
  {"number":4,"name":"…","type":"back","lensType":"ultraWide","sensorOrientation":90,"supportsFlash":true}
]
```

`lensType` is `wide`, `telephoto`, `ultraWide` or `unknown`. To use the 0.5×
ultra-wide lens of an iPhone, look up the camera with `"type":"back"` and
`"lensType":"ultraWide"` and send its `number`:

```json
{"id":"lens-1","action":"configure","camera":4}
```

Numbers differ between phones, so always read them from `status`; a number
that is not listed returns `invalid_camera`. Zoom, focus and exposure
capabilities belong to the selected camera: read `status` again after
switching. `capabilities.lensSelection.supported` only says that there is
more than one camera.

iPhones list each rear lens from app version 1.0.36 on. Older versions, and
Android phones, list one camera per direction, with `lensType` missing or
`unknown`.

### Image rotation

Set clockwise rotation through `configure`, `captureJob`, or
`startCaptureSession` using the existing controls object:

```json
{"id":"rotation-1","action":"configure","controls":{"rotation":90}}
```

`rotation` must be the integer `0`, `90`, `180`, or `270`; other values,
including null, strings and fractional numbers, return `invalid_control`.
Status reports `controls.rotation` and
`capabilities.rotation = {"supported":true,"values":[0,90,180,270]}`.
Older servers without that capability do not support the control.

The app starts at 0°. Omission keeps the current setting; 0 resets it.
Rotation is shared with the phone and browser UI and survives camera switches
and server restarts within the running app, but is not saved across app launches.
It is applied clockwise after the camera's EXIF/device orientation to new
photos and live preview. JPEG pixels are rotated, with width and height
swapped at 90°/270°. Existing gallery images are unchanged. At JPEG quality 100,
native bytes are preserved only at rotation 0; a rotated photo is re-encoded
at the selected quality. Focus/exposure points still use the unrotated camera
coordinates. For legacy `capture`, configure rotation first.

The browser REST API accepts the same flat control via
`POST /api/controls` with `{"rotation":90}` and returns it in
`GET /api/status`. Crops operate on the resulting rotated photo.

### Idempotent capture

```json
{
  "id":"job-1",
  "action":"captureJob",
  "requestId":"document-page-42",
  "camera":1,
  "resolution":"high",
  "flash":"off",
  "controls":{"jpegQuality":90,"rotation":90}
}
```

The response contains `job` and `duplicate`. Subsequent `captureJob` events
move through `accepted`, `focusing`, `capturing`, and a terminal `completed`,
`failed`, or `cancelled` state. A completed job contains Base64 JPEG data under
`job.result.photo.dataBase64`.

Replaying a `captureJob` with the same `requestId` after an ambiguous
disconnect returns the retained job snapshot instead of taking a second photo.
Do not reuse a request ID with different capture settings. If the phone app
itself restarts, its in-memory idempotency history is lost; check `status`
before replaying.

### Time lapse

```json
{
  "id":"session-1",
  "action":"startCaptureSession",
  "camera":1,
  "resolution":"high",
  "flash":"off",
  "controls":{},
  "plan":{"mode":"timeLapse","intervalSeconds":5,"count":20}
}
```

`count` is optional for time lapse. Progress is published as
`captureSession` events and is also available as the latest
`status.captureSession`. Cancel with:

```json
{"id":"cancel-1","action":"cancelCaptureSession","sessionId":"session_…"}
```

Because `startCaptureSession` is not idempotent, no client retries it after a
dropped socket. Polling `status.captureSession` is how each client follows a
running session across reconnects.

### Photo payloads

A completed job or session photo is a JSON object:

```json
{"mimeType":"image/jpeg","dataBase64":"…","width":4032,"height":3024}
```

Every client validates `mimeType` before decoding and rejects anything that
isn't `image/jpeg`.

## Certificate bootstrap

Download the CA from the URL shown by the app, then compare its SHA-256
fingerprint with the phone before trusting it:

```bash
curl --insecure --output camera-control-local-ca.crt \
  https://192.168.1.50:8080/ca.crt
openssl x509 -in camera-control-local-ca.crt -noout -fingerprint -sha256
```

`--insecure` is only for the initial CA download. Every client in this
repository verifies the certificate chain for the WebSocket connection itself.

Each port's README covers installation, the CLI, and library usage in that
language.
