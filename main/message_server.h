#pragma once

#include "esp_err.h"
#include "sd.h"

#define MESSAGE_FILE MOUNT_POINT "/message.json"

esp_err_t message_server_recover(void);
esp_err_t message_server_start(void);
