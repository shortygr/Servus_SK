#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "cJSON.h"

#define MESSAGE_MAX_COUNT 128
#define MESSAGE_EMOJI_NAME_MAX 100
#define MESSAGE_DEFAULT_COLOR "#38bdf8"

bool message_emoji_name_valid(const char *name);
bool message_document_valid(const cJSON *root);
