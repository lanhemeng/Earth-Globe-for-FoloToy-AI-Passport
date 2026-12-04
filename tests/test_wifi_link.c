#include <assert.h>
#include <string.h>

#include "wifi_status.h"

int main(void)
{
    // 未保存网络：离线或热点模式。
    assert(wifi_link_classify(false, false, false, 0) == WIFI_LINK_OFF);
    assert(wifi_link_classify(false, false, true, 0) == WIFI_LINK_HOTSPOT);

    // 有凭据：连接中，失败多次后转为不可用，但获得 IP 后立即恢复在线。
    assert(wifi_link_classify(true, false, false, 0) == WIFI_LINK_CONNECTING);
    assert(wifi_link_classify(true, false, false, WIFI_LINK_FAILED_ATTEMPTS - 1) ==
           WIFI_LINK_CONNECTING);
    assert(wifi_link_classify(true, false, false, WIFI_LINK_FAILED_ATTEMPTS) == WIFI_LINK_FAILED);
    assert(wifi_link_classify(true, false, true, WIFI_LINK_FAILED_ATTEMPTS) == WIFI_LINK_FAILED);
    assert(wifi_link_classify(true, true, false, 0) == WIFI_LINK_ONLINE);
    assert(wifi_link_classify(true, true, true, 255) == WIFI_LINK_ONLINE);

    // 每种状态都有非空文案和颜色。
    const wifi_link_t all[] = { WIFI_LINK_OFF, WIFI_LINK_CONNECTING, WIFI_LINK_ONLINE,
                                WIFI_LINK_HOTSPOT, WIFI_LINK_FAILED };
    for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); ++i) {
        const wifi_link_style_t style = wifi_link_style(all[i]);
        assert(style.text != NULL && style.text[0] != '\0');
        assert(style.color != 0);
        assert(strlen(style.text) <= 9);  // 顶部状态栏宽度有限
    }

    // 退避：2s 起步翻倍，配网模式 5s 封顶，后台模式 30s 封顶。
    assert(wifi_link_backoff_ms(0, false) == 2000);
    assert(wifi_link_backoff_ms(1, false) == 4000);
    assert(wifi_link_backoff_ms(2, false) == 8000);
    assert(wifi_link_backoff_ms(3, false) == 16000);
    assert(wifi_link_backoff_ms(4, false) == 30000);
    assert(wifi_link_backoff_ms(200, false) == 30000);
    assert(wifi_link_backoff_ms(0, true) == 2000);
    assert(wifi_link_backoff_ms(1, true) == 4000);
    assert(wifi_link_backoff_ms(2, true) == 5000);
    assert(wifi_link_backoff_ms(200, true) == 5000);
    return 0;
}
