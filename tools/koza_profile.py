"""Leave diagnostic ALSA capture to the bench client during PipeWire playback."""
from contextlib import contextmanager
import json
from pathlib import Path
import subprocess
import time

OUTPUT = "output:analog-stereo"


def find_card(card):
    if not card.isdigit() or Path(f"/proc/asound/card{card}/usbid").read_text().strip() != "cafe:4b5c":
        raise RuntimeError("Koza card disappeared")
    cards = json.loads(subprocess.check_output(["pactl", "-f", "json", "list", "cards"], timeout=2))
    matches = [c for c in cards if str(c["properties"].get("alsa.card")) == card
               and "Koza_Duplex" in c["name"]]
    if len(matches) > 1:
        raise RuntimeError("ambiguous PipeWire card")
    return matches[0] if matches else None


def switch(card, before, profile):
    now = find_card(card)
    if not now or (now["index"], now["name"]) != (before["index"], before["name"]):
        raise RuntimeError("card changed")
    subprocess.run(["pactl", "set-card-profile", before["name"], profile], check=True, timeout=2)
    for _ in range(20):
        now = find_card(card)
        if now and now["index"] == before["index"] and now["active_profile"] == profile:
            print("OBS profile", profile)
            return
        time.sleep(.05)
    raise RuntimeError("profile transition timeout")


@contextmanager
def output_only(card):
    """Use with the decimal ALSA card number. Close diagnostics before exiting."""
    for _ in range(25):
        before = find_card(card)
        if before:
            break
        time.sleep(.1)
    if not before:
        raise RuntimeError("missing Koza card")
    output = before["profiles"].get(OUTPUT)
    if not output or not output["available"] or output["sinks"] != 1 or output["sources"] != 0:
        raise RuntimeError("no isolated stereo output")
    old = before["active_profile"]
    try:
        if old != OUTPUT:
            switch(card, before, OUTPUT)
        if Path(f"/proc/asound/card{card}/pcm0c/sub0/status").read_text().strip() != "closed":
            raise RuntimeError("capture busy")
        yield
    finally:
        if old != OUTPUT:
            switch(card, before, old)
