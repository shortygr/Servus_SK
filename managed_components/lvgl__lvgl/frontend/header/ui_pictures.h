#ifndef UI_PICTURES_H
#define UI_PICTURES_H

#ifdef __cplusplus
extern "C" {
#endif

/* Call with the LVGL adapter lock held, after the SD card is mounted. */
void ui_pictures_show(void);

#ifdef __cplusplus
}
#endif

#endif
