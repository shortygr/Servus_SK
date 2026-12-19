# Servus_SK

## Messages on an SD card

Place a file named `message.json` at the root of a FAT-formatted SD card and
insert it before starting the device. For example:

```json
{"messages": [{"issuer": "Alice", "text": "Hello!"}]}
```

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
`.bin` files in that directory. Touch a name to show the image and use Back to
return to the list. RGB565A8 transparency is preserved; large pictures are
scaled to fit. Images are decoded into RAM, so they must fit in available
memory. Missing directories and unreadable images are reported on screen and
in the log.

To show the list, include `ui_pictures.h` in `main.c` and call
`ui_pictures_show()` while holding the LVGL adapter lock, after the SD card
and adapter are initialized. Calling it again refreshes the list. The existing
startup screen is unchanged. Saving messages through the Wi-Fi editor switches
the display back to the message list.

## Wi-Fi message editor

Create `wifi_password.txt` at the root of the SD card containing the requested
WPA2 password on one line (8–63 printable ASCII characters). Keep this file
private and do not commit it. The device reads it on startup; if it is missing
or invalid, the display still works but the access point will not start.

Connect to the `SERVUS_SK` Wi-Fi network and open `http://192.168.4.1/` in a
browser. Add, edit, search, or delete messages there; each successful save updates
`message.json` and refreshes the display. Changes from another editor are
detected: reload the page before trying again. The editor supports up to 64 KiB
of JSON and accepts a top-level array or an object containing a `messages` array.
Keep the SD card inserted while the device is running.

If a save times out, it may still have reached the SD card. Reload messages
before editing again to check the result.

Anyone connected to this access point can edit messages. The password file is
stored unencrypted on the SD card. The server uses HTTP, not HTTPS.
