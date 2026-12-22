# Headset controls

What the keys and the LED do with Koza running on the KZ T1. Two keys: the
**T1 key** on the adapter, and the **in-line key** on the microphone unit of
the cable. The T1 key sets the sound, the in-line key controls the player.

## Gestures

| Gesture | How |
|---|---|
| Tap | one short press; acts 0.3 s after the release |
| Double press | the second press within 0.3 s after the first is released |
| Hold | held for 0.65 s; acts at once, while the key is still down |

Timing: `core/gesture.c`.

## The menu

| Key | Tap | Double press | Hold |
|---|---|---|---|
| T1 key | next equalizer preset | — | next transparency level |
| In-line key | Play / Pause | — | next track |

Media keys go to the host as HID consumer controls (Play/Pause 0xcd, Next
Track 0xb5), so they work in any player that follows the system media keys.
Checked on Linux and Android.

## Transparency and the LED

Transparency is the codec sidetone: the microphone mixed into the headphones.
Each hold of the T1 key goes to the next level in a cycle, and the LED shows it:

| Level | LED |
|---|---|
| Off | off |
| +6 dB | blue |
| +12 dB | green |
| +18 dB | red |

- **Howl or shout.** When the microphone overloads, Koza turns transparency
  off and the LED goes dark. The level comes back by itself once the
  microphone has been quiet for 2 s (`core/sidetone_guard.c`).
- **In-line key press.** The key shorts the microphone, so while it is down
  transparency is off and the recording to the host is muted, and for 0.3 s
  after the release. This hides the press clicks in the headphones and in the
  recording.

## Equalizer presets

Cycle: flat, warm, clear. On a change, from the key or the host, the LED
lights in the preset's colour for 1 s, then shows the transparency level
again. The sound changes smoothly, over 20 ms.

| Preset | Sound | LED for 1 s |
|---|---|---|
| Flat | unchanged | white |
| Warm | highs 6 dB quieter | yellow |
| Clear | lows quieter | cyan |

## Settings kept in flash

The flash build (`koza`) saves the transparency level, the equalizer preset,
the hum filter and the noise mode 3 s after the last change, and starts with
them at the next power-up. The RAM build (`koza_ram`) keeps them only for its
session.

## From the host

The same settings, and two that have no key, through
[`tools/koza_ctl.py`](../tools/koza_ctl.py):

```
python3 tools/koza_ctl.py                 # current preset and level
python3 tools/koza_ctl.py level 12        # transparency off, 6, 12 or 18
python3 tools/koza_ctl.py eq warm         # flat, warm or clear
python3 tools/koza_ctl.py hum off         # mains hum filter on the recording (default on)
python3 tools/koza_ctl.py noise spectral  # recording noise reduction: off, on (gate) or spectral (default)
python3 tools/koza_ctl.py mic -10         # microphone volume in dB, or mute / unmute
python3 tools/koza_ctl.py stock           # end the session: back to the stock firmware
```

Playback volume is the host's own volume control.

## Stock firmware

- **Hold the T1 key while plugging the T1 in:** the stock firmware starts
  instead of Koza, for this power-up.
- `tools/koza_ctl.py stock` does the same from a running Koza.
- Koza starts again at the next power-up. If Koza fails to start, the switch
  falls back to the stock firmware by itself
  ([standalone-boot.md](standalone-boot.md)).

## Known limits

- The in-line key is read from the microphone signal: the press is a jump to
  full scale. Koza ignores a jump that follows loud sound within 20 ms
  (`core/mic_key.h`), but a sharp knock on the microphone out of silence can
  still pass for a press.
- Transparency has an audible latency at every level.
- Details of each part: [firmware.md](firmware.md).
