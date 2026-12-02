# ESP32 Tripod remotes

Two Arduino sketches for an ESP32 that control NetCam's Tripod Mode without
touching the phone in its holder:

| Sketch | Input | Take photo | Delete photo | Next photo |
| --- | --- | --- | --- | --- |
| [`tripod_buttons/`](tripod_buttons/) | Two push buttons | NEXT button (GPIO 26) | DELETE button (GPIO 25) | NEXT button (GPIO 26) |
| [`tripod_ir_remote/`](tripod_ir_remote/) | One or two infrared remotes | RIGHT key | LEFT key | RIGHT key |

Both sketches work the same way. NEXT / RIGHT takes a photo while the phone
shows the preview (`GET /photo`) and keeps the photo while the phone shows it
for review (`GET /next`); DELETE / LEFT deletes the photo shown for review
(`GET /delete`). Keep and delete return the phone to the preview.

## Common setup

1. Install the ESP32 core in the Arduino IDE (Boards Manager: *esp32* by
   Espressif).
2. Copy the sketch's `config.example.h` to `config.h` in the same folder and
   set Wi-Fi name, password and the server address shown on the phone, for
   example `http://192.168.1.50:8080`. `config.h` is ignored by git.
3. Open the `.ino` file, select your board and upload.
4. Open the Serial Monitor at 115200 baud to see each request and answer.

With `arduino-cli`:

```bash
cp tripod_buttons/config.example.h tripod_buttons/config.h   # then edit it
arduino-cli compile --fqbn esp32:esp32:esp32 tripod_buttons
arduino-cli upload  --fqbn esp32:esp32:esp32 -p /dev/ttyUSB0 tripod_buttons
```

## Push buttons: `tripod_buttons`

No extra libraries. Each button goes from its pin to `GND`; the sketch turns
on the internal pull-up, so no resistors are needed.

```
GPIO 25 ──[ DELETE ]── GND
GPIO 26 ──[ NEXT   ]── GND
```

| Button | Phone shows the preview | Phone shows a photo for review |
| --- | --- | --- |
| NEXT | Take a photo (`GET /photo`) | Keep it, back to the preview (`GET /next`) |
| DELETE | Nothing | Delete it, back to the preview (`GET /delete`) |

So pressing NEXT again and again shoots and keeps photo after photo, and
DELETE throws away the one on screen. For NEXT the sketch first asks the phone
what it is showing (`GET /remote/state`) and then picks the matching call.

## Infrared remote: `tripod_ir_remote`

Hardware:

- [Grove - Infrared Receiver](https://wiki.seeedstudio.com/Grove-Infrared_Receiver/)
  (3.3–5 V)
- [FriendlyElec Remote Control](https://www.friendlyelec.com/index.php?route=product/product&product_id=126),
  standard NEC protocol, address `0x003B`

Library: **IRremote** by Armin Joachimsmeyer, 4.x (Library Manager, or
`arduino-cli lib install IRremote`). Seeed's wiki uses IRLib2, which does not
support the ESP32.

Wiring of the Grove cable:

| Grove wire | ESP32 |
| --- | --- |
| Yellow (SIG) | GPIO 4 |
| White (NC) | not connected |
| Red (VCC) | 3V3 |
| Black (GND) | GND |

The two keys:

| Key | Printed in the Serial Monitor | Phone shows the preview | Phone shows a photo for review |
| --- | --- | --- | --- |
| RIGHT | `Key: protocol NEC address 0x003B command 0x12` | Take a photo (`GET /photo`) | Keep it, back to the preview (`GET /next`) |
| LEFT | `Key: protocol NEC address 0x003B command 0x10` | Nothing | Delete it, back to the preview (`GET /delete`) |

So pressing RIGHT again and again shoots and keeps photo after photo, and LEFT
throws away the one on screen. For RIGHT the sketch first asks the phone what
it is showing (`GET /remote/state`) and then picks the matching call.

The remotes and their keys are listed in the key table at the top of
`tripod_ir_remote.ino`, one row per remote:

```cpp
const Remote kRemotes[] = {
    // name, address, left, right
    // 0xDC2308F7 left, 0xDC2348B7 right
    {"FriendlyARM", 0x3B, 0x10, 0x12},
    // 0x20DFE01F left, 0x20DF609F right
    {"LG TV", 0x04, 0x07, 0x06},
};
```

All remotes in the table work side by side. Only keys with the address of a
row count (either byte order is accepted, and so is a second address byte of
extended NEC remotes); other remotes in the room are ignored. Holding a key
fires once, not repeatedly. After a key of the table the Serial Monitor also
prints the remote and the key, for example `FriendlyARM: right`.

### Second row: TV remote with `0x20DF....` codes

The second row is a TV remote whose arrow keys send these 32-bit codes:

| Key | Code | Printed in the Serial Monitor | Action |
| --- | --- | --- | --- |
| LEFT | `0x20DFE01F` | `Key: protocol NEC address 0x0004 command 0x07` | Delete the shown photo |
| RIGHT | `0x20DF609F` | `Key: protocol NEC address 0x0004 command 0x06` | Take a photo, or keep the shown one |

Such a code, as printed by older IRremote versions and found in code lists on
the web, is address, inverted address, command and inverted command, each byte
with its bits in reverse order: `0x20` → address `0x04`, `0xE0` → command
`0x07`, `0x60` → command `0x06`. To swap the two keys of a remote, swap the
two values of its row. Delete a row to turn a remote off.

## Other remotes, such as an old TV remote

Almost any consumer infrared remote works: TV, DVD player, set-top box, hi-fi,
projector, or the small remotes sold with Arduino kits. The IRremote library
decodes all common protocols, and the Grove receiver picks up the usual
36–40 kHz carriers. A remote you no longer use is best, since every press also
reaches the device it belongs to.

### Add a row to the key table

1. Point the remote at the receiver and press the two keys you want to use.
   The Serial Monitor prints one line per key, also for remotes that are not
   in the table yet:

   ```
   Key: protocol SAMSUNG address 0x0707 command 0x65
   Key: protocol SAMSUNG address 0x0707 command 0x62
   ```

2. Add a row to `kRemotes` at the top of `tripod_ir_remote.ino`:

   ```cpp
   // name, address, left (deletes the photo), right (takes a photo or keeps it)
   {"Samsung TV", 0x0707, 0x65, 0x62},
   ```

   A key the remote does not have, or that should do nothing, is `-1`.

3. Upload again.

The values above are only an example: codes differ between brands and even
between models of one brand, so always read them from your own remote. Any two
keys work; the arrow keys, channel up/down or rewind/fast-forward are handy
choices.

### Which protocol to expect

| Remote | Usual protocol printed |
| --- | --- |
| FriendlyElec, Arduino kit remotes ("Car MP3", 17/21 keys), many no-name devices | `NEC` (or `NEC2`, treated as `NEC`) |
| LG TVs | `NEC` or `LG` |
| Samsung TVs | `SAMSUNG` |
| Sony TVs and players | `SONY` (each press is sent several times; the sketch acts once) |
| Philips and many European TVs, Windows Media Center remotes | `RC5` or `RC6` |
| Panasonic, Technics | `PANASONIC` or `KASEIKYO` |
| JVC | `JVC` |
| Sharp, Denon | `SHARP`, `DENON` |
| Apple Remote (aluminium or white) | `APPLE` |

The protocol is only printed for information: the key table matches a remote
by its address.

### When nothing or nothing useful is printed

| Symptom | Cause and fix |
| --- | --- |
| No line at all | Check wiring (yellow wire on `PIN_IR_RECEIVER`), aim directly at the receiver from less than 3 m. Phone cameras show whether the remote's LED lights up. |
| No line, other remotes work | The remote uses a carrier the Grove receiver ignores, for example Bang & Olufsen (455 kHz), or it is a radio (RF or Bluetooth) remote. Use another remote. |
| `UNKNOWN` is ignored, keys never react | An air conditioner or other remote with long, unusual frames. Use another remote. |
| The same key prints different commands | RC5/RC6 flip a toggle bit per press; the sketch already ignores it. If the codes still change, the key sends a sequence: use another key. |
| Two keys print the same command | Some remotes send the same command with different addresses. Add one row per address, each with one key and `-1` for the other, or pick other keys. |

### Changing the code: more keys or a different action

The keys are mapped in `handleKey()` in `tripod_ir_remote.ino`. To add a
third key that always takes a photo, also from the review step (`GET /photo`
keeps the shown photo and takes the next one), add a column to the `Remote`
struct and a value to each row of the key table:

```cpp
struct Remote {
  const char* name;
  uint16_t address;
  int16_t left;   // delete the shown photo
  int16_t right;  // take a photo, or keep the shown one
  int16_t photo;  // always take a photo
};

const Remote kRemotes[] = {
    {"FriendlyARM", 0x3B, 0x10, 0x12, 0x0D},
    {"LG TV", 0x04, 0x07, 0x06, 0x40},
};
```

and one block to `handleKey()`:

```cpp
    if (data.command == remote.photo) {
      callTripod("/photo");
      return true;
    }
```

inside the loop, next to the LEFT and RIGHT blocks.

## Status LED

Both sketches use the on-board LED (GPIO 2, set `PIN_STATUS_LED` to `-1` to
turn it off):

| LED | Meaning |
| --- | --- |
| On | Connecting to Wi-Fi |
| One short blink | Done |
| Two slow blinks | The Tripod screen is not open on the phone |
| Five fast blinks | Other error: camera busy, a photo is being taken right now, network or server error |

## HTTPS

With HTTPS enabled in the app, download the phone's `/ca.crt` once, check its
SHA-256 fingerprint against the server screen (see the
[Tripod README](../README.md#curl-examples)), paste the certificate into
`NETCAM_CA_CERT` in `config.h` and switch `NETCAM_BASE_URL` to `https://`.
