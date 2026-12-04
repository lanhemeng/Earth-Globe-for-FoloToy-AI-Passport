#include "rotate_speed.h"

static const char *const LABELS[ROTATE_LEVEL_MAX + 1] = {
    "OFF", "1x", "2x", "4x", "8x",
};

float rotate_deg_per_sec(uint8_t level)
{
    if (level == 0) return 0.0f;
    if (level > ROTATE_LEVEL_MAX) level = ROTATE_LEVEL_MAX;
    return ROTATE_BASE_DEG_PER_SEC * (float)(1u << (level - 1));
}

const char *rotate_level_label(uint8_t level)
{
    if (level > ROTATE_LEVEL_MAX) level = ROTATE_LEVEL_MAX;
    return LABELS[level];
}
