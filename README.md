# Earth Globe for FoloToy AI Passport

把 [M5StopwatchEarth](https://github.com/m-tkg/M5StopwatchEarth) 的地球昼夜显示移植到
[FoloToy AI Passport](https://gitee.com/FoloToy/ai-passport)（ESP32-C3、8 MB Flash、
240×320 ST7789P3、三个 ADC 按键）。

- 按当前 UTC 时间计算太阳直射点，昼面用 Blue Marble，夜面用 Black Marble（含城市灯光），
  晨昏线平滑过渡。
- 三键操作：旋转地球、打开设置菜单、切换夜面。
- 地球之外还可以切换月球与七颗行星（使用 JPL 近似轨道要素与 IAU 自转模型）。
- Wi-Fi 配网（SoftAP + 网页表单）后通过 SNTP 校时；时间未同步时显示 `--:--`。
- 设置（天体、夜面、亮度、Wi-Fi 凭据）保存在 NVS。

## 操作

| 操作 | 地球页 | 菜单页 |
| --- | --- | --- |
| UP 短按 | 向西旋转 15° | 选中上一项 |
| DOWN 短按 | 向东旋转 15° | 选中下一项 |
| UP / DOWN 长按 | 向西 / 向东旋转 45° | — |
| OK 短按 | 打开菜单 | 执行当前项 |
| OK 长按 | 切换夜面显示 | 返回地球 |

菜单项：天体（Earth / Moon / Mercury / Venus / Mars / Jupiter / Saturn / Uranus /
Neptune）、夜面显示、Wi-Fi 校时、亮度（25/50/75/100%）、关于。

Wi-Fi 配网：进入 “Wi-Fi time sync” 后设备开启热点 `EarthGlobe-XXXX`（密码
`earth1234`）。手机连接后访问 `http://192.168.4.1`，填写家里的 Wi-Fi 名称与密码并保存，
设备重启后连接并通过 SNTP 校时。

## 构建

环境：ESP-IDF 5.5.3（ESP32-C3）。

```sh
idf.py set-target esp32c3
idf.py build
```

应用镜像约 1.3 MB，分区表为：

| 分区 | 偏移 | 大小 |
| --- | ---: | ---: |
| nvs | 0x9000 | 24 KB |
| phy_init | 0xF000 | 4 KB |
| factory (app) | 0x10000 | 4032 KB |
| earth (data) | 0x400000 | 4 MB |

## 纹理数据

地球与行星纹理不放进应用镜像，需要单独生成并写入 `earth` 分区：

```sh
python tools/make_earth_data.py          # 生成 data/earth.bin（约 3.25 MB）
python tools/make_earth_data.py --flash  # 生成并写入设备（0x400000）
```

工具会下载并转换：

- 昼：Blue Marble Next Generation（NASA Earth Observatory）
- 夜：Black Marble 2016（NASA Earth Observatory）
- 月球与行星：Solar System Scope（CC BY 4.0，Wikimedia Commons 转载）

未烧录数据时应用仍可启动，并在地球页提示 `No texture data`。

烧录固件与数据（增量开发）：

```sh
idf.py flash
python tools/make_earth_data.py --flash
```

## 测试

```sh
# 需要主机 C 编译器；Windows 上可用 MSVC / MinGW
cc -std=c11 -Icomponents/earth_core/include \
   tests/test_earth_core.c components/earth_core/src/earth_core.c \
   components/earth_core/src/earth_planets.c -lm -o test_earth_core
./test_earth_core
```

`tools/validate.sh --static` 会运行仓库检查与全部主机测试，`--firmware` 构建并校验合并镜像。

## 与 M5StopwatchEarth 的差异

- 屏幕从 466×466 AMOLED 变为 240×320 ST7789P3；地球绘制到 240×240 的 LVGL canvas。
- 移除触摸操作：没有国家点选、国界轮廓、时区查询和双指缩放。
- 纹理降采样：昼 1024×512、夜 512×256、行星 512×256，总数据约 3.25 MB 以适配 8 MB Flash。
- 无 PSRAM：纹理通过 Flash mmap 读取，帧缓冲使用内部 RAM。
- 无电池 RTC：断电后需要重新 SNTP 校时。
- 不启用 BLE、音频和深度睡眠。
- 未实现自动旋转与惯性；旋转为按键步进。

原 M5Stack 工程完整保留在 `legacy/`，便于对照。

## 数据来源与许可

源代码遵循 [MIT License](LICENSE)。纹理数据遵循各自来源的许可：

- 昼/夜图像：NASA Earth Observatory（Blue Marble Next Generation、Black Marble 2016）
- 月球与行星：Solar System Scope，CC BY 4.0
- 固件使用 ESP-IDF 与 [LVGL](https://lvgl.io/)（均为 MIT License）。
