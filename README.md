# Servus_SK

## Using the apps

The logo appears for five seconds at startup, followed by the rev counter and
its engine simulation. The simulation stops when another app is selected and
restarts at idle when returning to Rev.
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
browser. Add, edit, search, or delete messages there; each successful save updates
`message.json` and refreshes the display if Messages is open. Other apps stay
active, and Messages loads the latest data when selected. Changes from another editor are
detected: reload the page before trying again. The editor supports up to 128
messages and 64 KiB of JSON in an object containing a `messages` array.
Keep the SD card inserted while the device is running.

If a save times out, it may still have reached the SD card. Reload messages
before editing again to check the result.

Anyone connected to this access point can edit messages. The password file is
stored unencrypted on the SD card. The server uses HTTP, not HTTPS.
