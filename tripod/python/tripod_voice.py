#!/usr/bin/env python3
"""Voice-controlled remote shutter for NetCam's Tripod Mode.

Listens on the microphone with Vosk (offline speech recognition) and calls
the login-free links /photo, /next and /delete of a running NetCam server, so
the phone in the holder is never touched. The Tripod screen must be open on
the phone, otherwise every action answers 409 tripod_inactive.

Spoken commands:
    "photo", "shoot" or "cheese"  take a photo and show it for review
    "next" or "keep"              keep the shown photo, back to the preview
    "delete" or "remove"          delete the shown photo, back to the preview

Usage:
    tripod_voice.py BASE_URL [--save DIR] [--lang en-us] [--device N] [--ca FILE]

Press Ctrl+C to quit.
"""

from __future__ import annotations

import argparse
import json
import os
import queue
import sys

import sounddevice as sd
from vosk import KaldiRecognizer, Model, SetLogLevel

from tripod_shutter import EXIT_ERROR, EXIT_OK, TripodError, TripodShutter

# Spoken word -> action. The recognizer is restricted to exactly these words,
# which makes the small Vosk model far more reliable than free dictation.
COMMANDS = {
    "photo": "photo",
    "shoot": "photo",
    "cheese": "photo",
    "next": "next",
    "keep": "next",
    "delete": "delete",
    "remove": "delete",
}


def find_action(text: str) -> str | None:
    """Returns the action of the first command word in ``text``, if any."""
    for word in text.split():
        action = COMMANDS.get(word)
        if action:
            return action
    return None


def run_action(shutter: TripodShutter, action: str, save_dir: str | None) -> None:
    """Calls the link for ``action`` and prints the outcome."""
    if action == "photo":
        photo = shutter.photo()["photo"]
        print(f"  photo taken {photo['takenAt']} ({photo['sizeBytes']} bytes)")
        if save_dir:
            path = os.path.join(save_dir, f"{photo['id']}.jpg")
            shutter.download(path)
            print(f"  saved {path}")
    elif action == "next":
        shutter.next()
        print("  kept, back to the preview")
    elif action == "delete":
        deleted = shutter.delete().get("deleted")
        print("  deleted, back to the preview" if deleted else "  nothing to delete")


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="Voice remote shutter for NetCam's Tripod Mode.")
    parser.add_argument("base_url", nargs="?", help="server address, e.g. http://192.168.1.50:8080")
    parser.add_argument("--save", metavar="DIR", help="download every taken photo into DIR")
    parser.add_argument("--lang", default="en-us", help="Vosk model language (default: en-us)")
    parser.add_argument("--device", type=int, metavar="N", help="input device index (default: system default)")
    parser.add_argument("--list-devices", action="store_true", help="list audio devices and exit")
    parser.add_argument("--ca", metavar="FILE", help="CA certificate for HTTPS (the phone's /ca.crt)")
    parser.add_argument("--timeout", type=float, default=15, metavar="SECONDS")
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    if args.list_devices:
        print(sd.query_devices())
        return EXIT_OK
    if not args.base_url:
        parser.error("BASE_URL is required")
    if args.save:
        os.makedirs(args.save, exist_ok=True)

    shutter = TripodShutter(args.base_url, args.ca, args.timeout)
    try:
        state = shutter.state()
    except TripodError as error:
        print(f"error: {error}", file=sys.stderr)
        return error.exit_code
    if not state.get("active"):
        print("note: Tripod Mode is not open on the phone yet; open it to use the commands")

    # The model (about 40 MB) is downloaded to ~/.cache/vosk on first use.
    print("Loading voice model...")
    SetLogLevel(-1)
    try:
        model = Model(lang=args.lang)
    except Exception as error:  # vosk raises a bare Exception
        print(f"error: failed to load the Vosk model: {error}", file=sys.stderr)
        return EXIT_ERROR

    audio: queue.Queue[bytes] = queue.Queue()

    def on_audio(indata, frames, time, status) -> None:
        """Called from the audio thread for each block of samples."""
        audio.put(bytes(indata))

    try:
        samplerate = int(sd.query_devices(args.device, "input")["default_samplerate"])
        grammar = json.dumps([*COMMANDS, "[unk]"])
        recognizer = KaldiRecognizer(model, samplerate, grammar)

        with sd.RawInputStream(samplerate=samplerate, blocksize=8000, device=args.device,
                               dtype="int16", channels=1, callback=on_audio):
            print("\nVOICE MODE ACTIVE")
            print("-----------------")
            print("'photo', 'shoot', 'cheese' -> take a photo")
            print("'next', 'keep'             -> keep it, back to the preview")
            print("'delete', 'remove'         -> delete it, back to the preview")
            print("Press Ctrl+C to quit.")
            print("\nListening...\n")

            while True:
                try:
                    data = audio.get(timeout=0.1)
                except queue.Empty:
                    continue
                if not recognizer.AcceptWaveform(data):
                    continue
                text = json.loads(recognizer.Result()).get("text", "")
                action = find_action(text)
                if not action:
                    continue
                print(f"Command recognized: '{text}' -> {action.upper()}")
                try:
                    run_action(shutter, action, args.save)
                except TripodError as error:
                    print(f"  error: {error}")
                # Drop what was heard during the request, e.g. the shutter sound.
                while not audio.empty():
                    audio.get_nowait()
                recognizer.Reset()
    except KeyboardInterrupt:
        print("\nBye.")
    except Exception as error:  # PortAudio errors: no microphone, no permission
        print(f"error: microphone: {error}", file=sys.stderr)
        return EXIT_ERROR
    return EXIT_OK


if __name__ == "__main__":
    sys.exit(main())
