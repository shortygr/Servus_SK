#include "message_data.h"

#include <string.h>

bool message_emoji_name_valid(const char *name)
{
    if (name == NULL) return false;
    size_t length = strlen(name);
    if (length > MESSAGE_EMOJI_NAME_MAX ||
        (length > 0 && (name[0] == '.' || name[length - 1] == '.' || name[length - 1] == ' '))) {
        return false;
    }
    for (size_t i = 0; i < length; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c < 32 || c == 127 || strchr("/\\:*?\"<>|", c) != NULL) return false;
    }
    return true;
}

bool message_document_valid(const cJSON *root)
{
    if (!cJSON_IsObject(root)) return false;
    const cJSON *messages = cJSON_GetObjectItemCaseSensitive(root, "messages");
    if (!cJSON_IsArray(messages) || cJSON_GetArraySize(messages) > MESSAGE_MAX_COUNT) return false;

    const cJSON *item;
    cJSON_ArrayForEach(item, messages) {
        if (!cJSON_IsObject(item)) return false;
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(item, "name");
        const cJSON *body = cJSON_GetObjectItemCaseSensitive(item, "body");
        const cJSON *color = cJSON_GetObjectItemCaseSensitive(item, "color");
        const cJSON *emoji = cJSON_GetObjectItemCaseSensitive(item, "emoji");
        if (!cJSON_IsString(name) || !name->valuestring[0] ||
            !cJSON_IsString(body) || !body->valuestring[0] ||
            !cJSON_IsString(color) || strlen(color->valuestring) != 7 || color->valuestring[0] != '#' ||
            !cJSON_IsString(emoji) || !message_emoji_name_valid(emoji->valuestring)) return false;
        for (size_t i = 1; i < 7; i++) {
            char c = color->valuestring[i];
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
                return false;
            }
        }
    }
    return true;
}
