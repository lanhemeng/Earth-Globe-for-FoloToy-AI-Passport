#include <assert.h>
#include <string.h>

#include "rotate_speed.h"

int main(void)
{
    // 0 = 停止；1..4 = 1x/2x/4x/8x，1x 为 6 度/秒。
    assert(rotate_deg_per_sec(0) == 0.0f);
    assert(rotate_deg_per_sec(1) == 6.0f);
    assert(rotate_deg_per_sec(2) == 12.0f);
    assert(rotate_deg_per_sec(3) == 24.0f);
    assert(rotate_deg_per_sec(4) == 48.0f);
    // 越界按最大档处理，不能出现异常速度。
    assert(rotate_deg_per_sec(5) == 48.0f);
    assert(rotate_deg_per_sec(255) == 48.0f);

    assert(strcmp(rotate_level_label(0), "OFF") == 0);
    assert(strcmp(rotate_level_label(1), "1x") == 0);
    assert(strcmp(rotate_level_label(2), "2x") == 0);
    assert(strcmp(rotate_level_label(3), "4x") == 0);
    assert(strcmp(rotate_level_label(4), "8x") == 0);
    assert(strcmp(rotate_level_label(9), "8x") == 0);
    return 0;
}
