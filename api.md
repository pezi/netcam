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
| `authenticate` | Log in with the password; required before any other action |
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

| Field | Content |
| --- | --- |
| `protocolVersion` | `4` |
| `ready` | The camera is initialized and the app is in the foreground |
| `busy` | A photo is being taken right now |
| `previewClients` | Number of clients receiving live preview frames |
| `cameras` | Selectable cameras, see [Lens selection](#lens-selection) |
| `selectedCamera` | `number` of the selected camera, or `null` |
| `resolutions` | Selectable resolutions as `{"id","label"}`: `low`, `medium`, `high`, `veryHigh`, `ultraHigh`, `max` |
| `selectedResolution` | `id` of the selected resolution |
| `flash` | Current flash mode |
| `capabilities` | What the selected camera supports, with value ranges |
| `controls` | Current control values, see [Camera controls](#camera-controls) |
| `device` | Battery, thermal state, storage, foreground state and connected clients |
| `reliability` | State of the app's reliability mode |
| `captureSession` | Latest capture session, or `null`, see [Capture sessions](#capture-sessions) |

Capabilities and control values describe the selected camera and change when
another camera is selected. While `ready` is `false`, hardware capabilities
are reported as unsupported.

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

Selecting another camera resets zoom, focus and exposure to that camera's
defaults. Changing the resolution, or the app returning from the background,
restarts the camera: focus and exposure modes and points are reset, while zoom
and exposure offset are applied again. From app version 1.0.37, rotation, JPEG
quality, zoom and exposure offset are also remembered across app launches;
older versions reset zoom and exposure offset on every camera restart. Send
the controls you depend on with each `captureJob` to be independent of this.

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

Omission keeps the current setting; 0 resets it. Rotation is shared with the
phone and browser UI and survives camera switches and server restarts. From
app version 1.0.37 it is also remembered across app launches; older versions
start at 0°.
It is applied clockwise after the camera's EXIF/device orientation to new
photos and live preview. JPEG pixels are rotated, with width and height
swapped at 90°/270°. Existing gallery images are unchanged. At JPEG quality 100,
native bytes are preserved only at rotation 0; a rotated photo is re-encoded
at the selected quality. Focus/exposure points still use the unrotated camera
coordinates. For legacy `capture`, configure rotation first.

The browser REST API accepts the same flat control via
`POST /api/controls` with `{"rotation":90}` and returns it in
`GET /api/status`. Crops operate on the resulting rotated photo.

### Capture jobs

`captureJob` is the recommended way to take a photo: it reports progress, can
be cancelled and is safe to repeat.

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

| Field | Value |
| --- | --- |
| `requestId` | Required string of 1 to 128 characters, chosen by the client |
| `camera` | Required camera `number` |
| `resolution` | Required resolution `id` |
| `flash` | Required: `"off"`, `"auto"`, `"always"` or `"torch"` |
| `controls` | Optional [camera controls](#camera-controls), applied before the photo |

The response contains the accepted `job` and `duplicate`:

```json
{
  "id":"job-1",
  "ok":true,
  "result":{
    "duplicate":false,
    "job":{
      "id":"job_1787572800000000_example",
      "requestId":"document-page-42",
      "state":"accepted",
      "createdAt":"2026-08-24T12:00:00.000Z",
      "updatedAt":"2026-08-24T12:00:00.000Z",
      "cancellationRequested":false
    }
  }
}
```

The same socket then receives `captureJob` events with the job in the states
`accepted`, `focusing`, `capturing` and finally `completed`, `failed` or
`cancelled`. A completed job carries `result` (see
[Photo payloads](#photo-payloads)); a failed job carries `error` with `code`
and `message`.

Replaying a `captureJob` with the same `requestId` and the same parameters,
for example after an ambiguous disconnect, returns the retained job with
`"duplicate":true` instead of taking a second photo. The same `requestId` with
different parameters returns `duplicate_request_conflict`. Up to 100 finished
jobs are kept for 10 minutes. If the phone app itself restarts, this history
is lost; check `status` before replaying.

```json
{"id":"cancel-1","action":"cancelCaptureJob","jobId":"job_…"}
```

A job that is still `accepted` or `focusing` is cancelled before the photo. A
photo that is already being taken cannot be interrupted: the job ends as
`cancelled` without photo data, while the photo may remain in the app's
gallery. An unknown or expired `jobId` returns `job_not_found`.

### Synchronous capture

`capture` takes one photo and answers when it is done. It has no `requestId`,
so no client retries it after a dropped socket.

```json
{"id":"capture-1","action":"capture","camera":1,"resolution":"high","flash":"off"}
```

All three fields are required. It takes no `controls`; send `configure`
first. The result is a [photo payload](#photo-payloads).

### Capture sessions

`startCaptureSession` takes several photos on a schedule. `camera`,
`resolution`, `flash` and `plan` are required; `controls` is optional.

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

| `mode` | Photos | `count` | `intervalSeconds` | `delaySeconds` |
| --- | --- | --- | --- | --- |
| `burst` | Several in quick succession | 2 to 20, default 3 | 0 to 60, default 0.25 | not allowed |
| `delayed` | One, after a delay | not allowed | not allowed | 1 to 3600, default 3 |
| `interval` | A fixed number | 2 to 1000, default 10 | 1 to 86400, default 5 | not allowed |
| `timeLapse` | Until `count` or until cancelled | optional, 2 to 1000 | 1 to 86400, default 10 | not allowed |

`count` must be an integer; the two durations may be fractional. The interval
runs from the end of one photo to the start of the next. An unknown key, a
value out of range or a field that the mode does not allow returns
`invalid_capture_plan`. Only one session runs at a time; a second one returns
`capture_session_active`.

The response contains the `session`, and the same socket then receives a
`captureSession` event for every change:

```json
{
  "event":"captureSession",
  "session":{
    "id":"session_1787572800000000_example",
    "state":"waiting",
    "plan":{"mode":"timeLapse","count":20,"delaySeconds":0,"intervalSeconds":5},
    "capturedCount":3,
    "targetCount":20,
    "createdAt":"2026-08-24T12:00:00.000Z",
    "updatedAt":"2026-08-24T12:00:15.000Z",
    "nextCaptureAt":"2026-08-24T12:00:20.000Z",
    "cancellationRequested":false,
    "photos":[
      {"filename":"photo_1787572800000.jpg","mimeType":"image/jpeg","sizeBytes":183211,"watermarked":false,"takenAt":"2026-08-24T12:00:00.000Z"}
    ]
  }
}
```

| Field | Content |
| --- | --- |
| `state` | `scheduled`, `capturing`, `waiting`, then `completed`, `failed` or `cancelled` |
| `targetCount` | `count` of the plan, or `null` for an open-ended time lapse |
| `nextCaptureAt` | Time of the next photo while `waiting`, otherwise `null` |
| `photos` | The last 100 photos without their image data |
| `latestPhoto` | Only in the event that follows a photo: that photo including `dataBase64` |
| `error` | Only when `failed`: `code` and `message`; a session stops at its first failed photo |

The image data of a photo is sent once, in `latestPhoto`; it cannot be
requested again through this API. The photos also remain in the app's gallery,
within its configured limit.

```json
{"id":"cancel-2","action":"cancelCaptureSession","sessionId":"session_…"}
```

Cancelling returns the session as `cancelled`; cancelling a finished session
returns it unchanged. An unknown or expired `sessionId` returns
`capture_session_not_found`. Up to 20 sessions are kept, finished ones for 30
minutes.

Because `startCaptureSession` is not idempotent, no client retries it after a
dropped socket. Events are only sent to the socket that started the session;
after a reconnect, follow the session through `status.captureSession`.

### Live preview

```json
{"id":"preview-1","action":"startPreview","options":{"fps":4,"maxWidth":640,"jpegQuality":60}}
```

| Option | Range | Default |
| --- | --- | --- |
| `fps` | 0.5 to 10 | 4 |
| `maxWidth` | Integer from 160 to 1280 | 640 |
| `jpegQuality` | Integer from 20 to 90 | 60 |

`options` and each of its keys are optional. The response echoes the options
in effect as `{"options":{…}}`, and frames then arrive as events:

```json
{
  "event":"preview",
  "sequence":1,
  "capturedAt":"2026-08-24T12:00:01.000Z",
  "mimeType":"image/jpeg",
  "width":480,
  "height":640,
  "sizeBytes":32123,
  "dataBase64":"…"
}
```

Frames are for framing, not for recording: a frame that cannot be delivered in
time is dropped, and the stream pauses while a photo is taken. Image rotation
is already applied to the frames. Each socket has one preview; a second
`startPreview` replaces it with the new options. At most three clients receive
a preview at the same time; a fourth gets `preview_client_limit`. A camera without image streaming returns
`preview_unavailable`, an option out of range `invalid_preview`.

```json
{"id":"preview-2","action":"stopPreview"}
```

`stopPreview` answers `{"stopped":true}`, also when no preview was running.
Closing the socket stops the preview as well.

### Photo payloads

`capture`, a completed `captureJob` (`job.result`) and `latestPhoto` of a
session deliver a photo as Base64 JPEG:

```json
{
  "photo":{
    "filename":"photo_1787572800000.jpg",
    "mimeType":"image/jpeg",
    "sizeBytes":183211,
    "watermarked":false,
    "takenAt":"2026-08-24T12:00:00.000Z",
    "dataBase64":"…"
  },
  "camera":{"number":1,"name":"…","type":"back","lensType":"wide","sensorOrientation":90,"supportsFlash":true},
  "resolution":"high",
  "flash":"off"
}
```

`capture` and `captureJob` return the whole object; a session's `latestPhoto`
and `photos` entries are the inner `photo` object only. `sizeBytes` is the
size of the decoded JPEG. `watermarked` is `true` while the app has no
licence: the delivered photo then carries the app logo, and the original in
the phone's gallery stays unchanged. Every client validates `mimeType` before
decoding and rejects anything that isn't `image/jpeg`.

## Events

Messages without `id` are events. They can arrive at any time, also between a
request and its response.

| Event | Sent | Content |
| --- | --- | --- |
| `hello` | Once, when the socket opens | `protocolVersion`, `authenticationRequired` |
| `captureJob` | After `captureJob`, for every state change | `job` |
| `captureSession` | After `startCaptureSession`, for every change | `session` |
| `preview` | After `startPreview`, per frame | Frame fields, see [Live preview](#live-preview) |
| `previewError` | When a preview frame could not be encoded | `error` with `code` `preview_encoding_failed` |

## Errors

An error response has the form
`{"id":…,"ok":false,"error":{"code":"…","message":"…"}}`. `id` is `null` when
the request could not be read. Codes are stable; messages are English text for
logs.

| Code | Meaning |
| --- | --- |
| `invalid_message` | A binary frame was sent; only JSON text is accepted |
| `message_too_large` | The request exceeds 64 KiB; the socket is closed |
| `invalid_json` | The text is not a JSON object |
| `invalid_id` | `id` is missing or neither a string nor a number |
| `invalid_action` | `action` is missing or not a string |
| `unknown_action` | The action does not exist |
| `authentication_required` | An action was sent before `authenticate` |
| `invalid_credentials` | Wrong password; the socket is closed |
| `too_many_authentication_attempts` | More than 10 attempts per minute from one address; the socket is closed |
| `invalid_configure_request`, `invalid_capture_request`, `invalid_capture_job_request`, `invalid_cancel_job_request`, `invalid_capture_session_request`, `invalid_cancel_capture_session_request`, `invalid_preview_request` | A field of that action is missing or has the wrong type |
| `invalid_camera` | The camera number is not listed in `status` |
| `invalid_resolution` | The resolution `id` is not listed in `status` |
| `invalid_flash` | Unknown flash mode |
| `flash_not_supported` | The selected camera has no flash and a mode other than `off` was sent |
| `invalid_control` | Unknown control key, wrong type or value out of range |
| `control_not_supported` | The selected camera cannot apply the control |
| `invalid_request_id` | `requestId` is empty or longer than 128 characters |
| `duplicate_request_conflict` | `requestId` was already used with other parameters |
| `job_not_found` | The capture job does not exist or has expired |
| `invalid_capture_plan` | The `plan` of a capture session is not valid |
| `capture_session_active` | Another capture session is running |
| `capture_session_not_found` | The capture session does not exist or has expired |
| `invalid_preview` | A preview option is unknown or out of range |
| `preview_unavailable` | The selected camera cannot stream a preview |
| `preview_client_limit` | Three clients already receive a preview |
| `camera_busy` | Another photo is being taken |
| `camera_unavailable` | The app is in the background or the camera is not ready |
| `camera_error` | The camera reported an error; `message` has its text |
| `export_unavailable` | The photo was taken but could not be prepared for delivery |
| `internal_error` | Unexpected failure in the app |

A failed capture session can also report `capture_failed` in `session.error`.

## Connection rules

- Up to 8 sockets are accepted. A further connection is refused with HTTP 503
  and `{"error":"client_limit_reached"}`.
- A socket that has not authenticated within 10 seconds is closed with code
  4001. A wrong password closes it with 4003, too many attempts with 4029;
  further connections from that address get HTTP 429 until the minute is over.
- Requests on one socket are answered in order, and all camera commands of all
  clients run one after the other.
- The app must stay in the foreground. In the background the camera is
  released and camera actions return `camera_unavailable`.
- The API runs instead of the browser interface: the app serves one of the two
  at a time on its port.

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
