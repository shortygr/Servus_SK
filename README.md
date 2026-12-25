# Servus_SK

## Using the apps

The logo appears for five seconds at startup, followed by the rev counter and
its engine simulation. Copy `data/20261221_10ms.asc` from this repository to
the SD card as `/sdcard/data/20261221_10ms.asc` before starting the device.
The simulation reads it continuously across apps and loops back to the first
sample after the last. Its two header lines are followed by semicolon-separated
time (seconds, three decimal places), gear (0 is neutral), RPM and speed
(km/h); samples must start at zero and be spaced exactly 10 ms apart. Replace
the file on the card before startup to change the recording. Missing, unreadable,
or invalid recordings stop playback and report an error in the device log.

The simulation publishes a coherent sample every 10 ms and schedules a gauge
update on the LVGL task. If LVGL is busy, updates are coalesced to the latest
sample; actual timing depends on SD card access, display refresh and task scheduling.
Speed is shown without leading zeros, with fixed positions for each digit and
the km/h unit. The speed digits use the semi-bold italic Chakra Petch font,
while the gear indicator uses the semi-bold Chakra Petch font. The gear and
speed fonts are embedded in the firmware.
The arrows blink below 45 km/h and show as dim gray shadows at 45 km/h or
above.
The fuel indicator starts full and consumes 0.5% per kilometre, calculated
from the replay speed. It updates in whole-percent steps, continues across
replay loops, and stays empty after 200 km. Restarting resets it to full.
Distance is stored but not displayed; each fuel bar represents 10% and can
be partially filled. Active bars and the fuel icon turn yellow at 20% and red
at 10%; empty bars remain gray. The fuel box is positioned 15 px to the left
of its previous location. At 0%, replay stops and speed and RPM ramp linearly
to zero over five seconds.
Swipe upward from the white line at the bottom of any app screen to open the
menu. Choose Rev, Pictures, or Messages, or touch outside the icons to close
the menu without changing apps. The current screen remains visible behind the
dimmed menu.

Menu artwork is stored in `main/menu_icons` as 160 x 160 PNGs and matching
unpremultiplied BGRA byte arrays (`.argb`) embedded in the firmware.

## Messages on an SD card

Place a file named `message.json` at the root of a FAT-formatted SD card and
insert it before starting the device. For example:

```json
{"messages": [{"name": "Alice", "body": "Hello!", "color": "#38bdf8", "emoji": "smile"}]}
```

For a new board, start with `{"messages":[]}`. Each message needs a nonempty
`name` and `body`, a `#RRGGBB` color, and an `emoji` basename (use `""` for
no emoji). Old message formats are not supported.
Message names and bodies are UTF-8 and support German umlauts and ß.

Put matching emoji files on the card, for example `emojis/png/smile.png` for
the web editor and `emojis/bin/smile.bin` for the display. BIN files must be
LVGL 9 binary images; the basename must match. The editor offers matched
PNG/BIN pairs. Create both directories even if they are empty. Basenames may
be up to 100 bytes and must not start with a dot, end with a dot or space, or
contain FAT-invalid characters or path separators. The display shows the emoji
on the message detail screen; if
the BIN file is missing or unreadable, it shows "Emoji unavailable". Images
are decoded into RAM and must fit in available memory.

The app mounts the card at `/sdcard` using the board's SDMMC pins and reads
`/sdcard/message.json`. It reports a mount failure and does not format the
card. Application code can also write to the file using standard C file
functions.

The app partition now uses the space previously reserved for flash storage.
Flashing this partition layout can overwrite the old storage partition; back up
any data there first.

## Pictures on an SD card

Place LVGL 9 binary images, for example `bms.bin`, in the SD card's
`ressource` directory (`/sdcard/ressource/bms.bin`). The picture list displays
`.bin` files in that directory without their extensions. Touch a name to show
the image and use Back to return to the list. RGB565A8 transparency is
preserved; large pictures are scaled to fit. Images are decoded into RAM, so
they must fit in available memory. Missing directories and unreadable images
are reported on screen and in the log.

Choose Pictures from the menu to show the list. Returning to Pictures from
another app refreshes the list.

## Wi-Fi message editor

Create `wifi_password.txt` at the root of the SD card containing the requested
WPA2 password on one line (8–63 printable ASCII characters). Keep this file
private and do not commit it. The device reads it on startup; if it is missing
or invalid, the display still works but the access point will not start.

Connect to the `SERVUS_SK` Wi-Fi network and open `http://192.168.4.1/` in a
browser to add messages. Open `http://192.168.4.1/admin` to add, edit, or delete
messages. Each successful save updates `message.json` and refreshes the display
if Messages is open. Other apps stay active, and Messages loads the latest data
when selected. Changes from another editor are detected: reload the page before
trying again. The editor supports up to 128 messages and 64 KiB of JSON in an
object containing a `messages` array.
Keep the SD card inserted while the device is running.

If a save times out, it may still have reached the SD card. Reload messages
before editing again to check the result.

Anyone connected to this access point can edit messages. The password file is
stored unencrypted on the SD card. The server uses HTTP, not HTTPS.
