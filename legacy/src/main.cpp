// M5Stack StopWatch: 現在時刻の昼夜を反映した地球儀。
//   ドラッグ: 回転 (慣性つき) / 上部 2 ボタン同時押し: 初期位置に戻す
//   1 秒長押し: メニュー (Wi-Fi 設定、夜表示のあり/なし) / タップ: 国名表示と輪郭 (選択中はタップで解除) / BtnA: 自動回転 (OFF → 1x → 2x → 4x → 8x → OFF)
//   BtnB を押しながら上下ドラッグ: 拡大縮小 (上で拡大)
//   左下の電源ボタン: 電源オフ
//   メニューで天体 (地球, 月, 水星〜海王星) を切り替え。地球以外では国と日時の表示はしない
#include <M5Unified.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_partition.h>
#include <sys/time.h>
#include <time.h>

#include <cmath>

#include <lgfx/v1/panel/Panel_AMOLED.hpp>

#include "earth_core.h"
#include "planets.h"
#include "texture_format.h"
#include "ui_core.h"
#include "wifi_setup.h"

// 1 にするとフレーム時間などをシリアルに出す。
#ifndef EARTH_DEBUG
#define EARTH_DEBUG 0
#endif

namespace {

// 起動時・リセット時の視点: 赤道上、東京の経度。
constexpr float kHomeLat = 0.0f;
constexpr float kHomeLon = 139.69f;
constexpr float kAutoRotateDegPerSec = 6.0f;  // 自動回転 1x の速さ
constexpr int kAutoRotateMaxLevel = 4;        // 1x, 2x, 4x, 8x
constexpr float kInertiaDecayPerSec = 0.15f;  // 1 秒後に速度が 15% まで落ちる
constexpr float kInertiaStopDegPerSec = 1.0f;
constexpr uint32_t kStaticRedrawMs = 60 * 1000;
constexpr uint32_t kFullResDelayMs = 150;
constexpr uint32_t kNtpTimeoutMs = 20 * 1000;
constexpr uint32_t kLongPressMs = 1000;
constexpr int kLongPressTolerancePx = 10;
// タップとドラッグの境目。これ未満の移動はタップ扱い (M5Unified の flick 判定も揃える)。
constexpr int kTapMovePx = 12;
constexpr int kDragAxisDecidePx = kTapMovePx;  // この距離動いた時点で東西/南北の軸を決める
constexpr uint16_t kTapMaxMs = 800;           // これより長く押したらタップとみなさない (長押しより短く)
constexpr int kTapRadiusPx = 24;              // 海をタップしたとき、この範囲で最も近い国を選ぶ
constexpr int kTapProbeStepPx = 3;
constexpr float kMaxZoom = 8.0f;
constexpr float kZoomPxPerDouble = 120.0f;  // BtnB + 上下ドラッグでこの距離ごとに倍率が 2 倍 / 半分
constexpr uint32_t kResultShowMs = 3000;

M5Canvas canvas(&M5.Display);
int screen_w, screen_h;
float globe_cx, globe_cy;
float globe_base_r;  // 1 倍のときの地球の半径 (画面いっぱい)
float globe_r;       // 現在の半径 = globe_base_r * zoom
float zoom = 1.0f;   // 1..kMaxZoom

struct Texture {
  uint16_t w, h;
  const uint16_t* px;  // RGB565 (ネイティブエンディアン)
};
Texture day_tex, night_tex;

earth::GlobeView view;

// ---- 幾何テーブル (視点緯度が変わったときだけ作り直す) ----
uint32_t* geo = nullptr;  // screen_w * screen_h
float geo_lat = NAN;
int geo_step = 0;  // テーブルが有効なサンプリング間隔 (0 = 無効)

// ---- 昼夜計算用 LUT ----
constexpr int kLut = 1024;
float cos_lut[kLut];       // cos(経度差)
uint8_t weight_lut[kLut];  // 太陽高度の sin (-1..1) → 昼の重み
float shade_a[kLut];       // sin(緯度) * sin(太陽赤緯)
float shade_b[kLut];       // cos(緯度) * cos(太陽赤緯)
uint16_t sun_u16;

// 夜表示なしモード: 昼夜の重みを全部「昼」にして、地球全体を昼の画像で描く。NVS に保存する。
bool show_night = true;
// 表示中の天体。NVS に保存する。
earth::Body current_body = earth::Body::Earth;
inline bool isEarth() { return current_body == earth::Body::Earth; }
constexpr const char* kSettingsNamespace = "earth";

void loadSettings() {
  Preferences prefs;
  if (!prefs.begin(kSettingsNamespace, true)) return;  // 未保存なら既定値 (夜表示あり)
  show_night = prefs.getBool("night", true);
  const uint8_t b = prefs.getUChar("body", 0);
  current_body = b < earth::kBodyCount ? static_cast<earth::Body>(b) : earth::Body::Earth;
  prefs.end();
}

void saveSettings() {
  Preferences prefs;
  prefs.begin(kSettingsNamespace, false);
  prefs.putBool("night", show_night);
  prefs.putUChar("body", static_cast<uint8_t>(current_body));
  prefs.end();
}

void initLuts() {
  for (int i = 0; i < kLut; ++i) {
    cos_lut[i] = cosf((i + 0.5f) * 2.0f * static_cast<float>(M_PI) / kLut);
    weight_lut[i] = show_night ? earth::dayWeight((i + 0.5f) * 2.0f / kLut - 1.0f) : 255;
  }
}

void updateSun() {
  const earth::LatLon s = earth::subsolarPointOn(current_body, static_cast<int64_t>(time(nullptr)));
  const float decl = static_cast<float>(s.lat_deg) * static_cast<float>(M_PI) / 180.0f;
  for (int i = 0; i < kLut; ++i) {
    const float lat = (0.5f - (i + 0.5f) / kLut) * static_cast<float>(M_PI);
    shade_a[i] = sinf(lat) * sinf(decl);
    shade_b[i] = cosf(lat) * cosf(decl);
  }
  sun_u16 = earth::lonToU16(static_cast<float>(s.lon_deg));
}

// ---- 2 コアで行を分担して処理 ----
struct Job {
  void (*fn)(int y0, int y1, int step);
  int y0, y1, step;
};
SemaphoreHandle_t job_start, job_done;
Job worker_job;

void workerLoop(void*) {
  for (;;) {
    xSemaphoreTake(job_start, portMAX_DELAY);
    worker_job.fn(worker_job.y0, worker_job.y1, worker_job.step);
    xSemaphoreGive(job_done);
  }
}

void runParallel(void (*fn)(int, int, int), int step) {
  const int mid = (screen_h / 2 / step) * step;
  worker_job = {fn, mid, screen_h, step};
  xSemaphoreGive(job_start);
  fn(0, mid, step);
  xSemaphoreTake(job_done, portMAX_DELAY);
}

earth::GlobeView geo_view;  // buildGeoRows 用 (中心経度 0)

void buildGeoRows(int y0, int y1, int step) {
  const float inv_r = 1.0f / globe_r;
  for (int y = y0; y < y1; y += step) {
    const float ny = (globe_cy - (y + step * 0.5f)) * inv_r;
    uint32_t* row = geo + y * screen_w;
    // 中心経線について左右対称 (相対経度の符号が反転するだけ) なので右半分だけ計算する。
    for (int x = screen_w / 2; x < screen_w; x += step) {
      const float nx = (x + step * 0.5f - globe_cx) * inv_r;
      const uint32_t g = earth::geoEntry(geo_view, nx, ny);
      row[x] = g;
      const int xm = screen_w - step - x;
      if (xm >= 0) {
        row[xm] = g == earth::kOutside
                      ? g
                      : (g & 0xFFFF0000u) | static_cast<uint16_t>(-static_cast<int>(g & 0xFFFF));
      }
    }
  }
}

void ensureGeo(int step) {
  if (geo_step != 0 && geo_step <= step && geo_lat == view.centerLat()) return;
  geo_view.setCenter(view.centerLat(), 0);
  runParallel(buildGeoRows, step);
  geo_lat = view.centerLat();
  geo_step = step;
}

uint16_t view_lon_u16;

// 幾何テーブルの 1 要素から表示色 (M5GFX のバッファ形式 = バイトスワップ済み RGB565) を求める。
inline uint16_t shadePixel(uint32_t g, uint16_t lon0) {
  if (g == earth::kOutside) return 0;
  const uint16_t u = static_cast<uint16_t>(g + lon0);
  const uint32_t v = g >> 16;
  const int vi = v >> 6;
  const float sd = shade_a[vi] + shade_b[vi] * cos_lut[static_cast<uint16_t>(u - sun_u16) >> 6];
  int wi = static_cast<int>(sd * (kLut / 2) + (kLut / 2));
  if (wi < 0) wi = 0;
  if (wi >= kLut) wi = kLut - 1;
  const uint8_t w = weight_lut[wi];
  const uint32_t dw = day_tex.w, nw = night_tex.w;
  uint16_t c;
  if (!isEarth()) {
    // 地球以外は夜景の画像がないので、昼の画像を 1/8 の明るさにして夜側にする。
    const uint16_t d = day_tex.px[((v * day_tex.h) >> 16) * dw + ((u * dw) >> 16)];
    const uint16_t n = (d >> 3) & 0x18E3;
    c = w == 255 ? d : (w == 0 ? n : earth::blend565(d, n, w));
  } else if (w == 255) {
    c = day_tex.px[((v * day_tex.h) >> 16) * dw + ((u * dw) >> 16)];
  } else if (w == 0) {
    c = night_tex.px[((v * night_tex.h) >> 16) * nw + ((u * nw) >> 16)];
  } else {
    c = earth::blend565(day_tex.px[((v * day_tex.h) >> 16) * dw + ((u * dw) >> 16)],
                        night_tex.px[((v * night_tex.h) >> 16) * nw + ((u * nw) >> 16)], w);
  }
  return __builtin_bswap16(c);
}

// ---- 国 (タップで選択し、輪郭を黄色で描く) ----
const uint8_t* cmap = nullptr;   // 国番号マップ (flash をメモリマップ)
const uint8_t* cnames = nullptr; // 国名表 (同上)
uint16_t cmap_w, cmap_h, country_count;
const uint8_t* tzmap = nullptr;  // タイムゾーン番号マップ (flash をメモリマップ)
const char* tz_rules = nullptr;  // POSIX TZ 文字列の表 (同上)
uint16_t tzmap_w, tzmap_h, tz_count;
// 選択した地点のタイムゾーン。タイムゾーン不明なら経度から決めた時差 (秒) を使う。
ui::PosixTz selected_tz;
bool selected_tz_valid = false;
int32_t selected_fallback_offset = 0;
uint8_t selected_country = 0;    // 0 = 選択なし
constexpr uint16_t kOutlineColor = 0xE0FF;  // TFT_YELLOW をバイトスワップしたもの
constexpr int kMaxScreenW = 512;

inline uint8_t countryAtUV16(uint16_t u, uint32_t v) {
  return cmap[((v * cmap_h) >> 16) * cmap_w + ((uint32_t(u) * cmap_w) >> 16)];
}

inline bool inSelected(uint32_t g, uint16_t lon0) {
  if (g == earth::kOutside) return false;
  return countryAtUV16(static_cast<uint16_t>(g + lon0), g >> 16) == selected_country;
}

// 選択中の国の境目 (選択国かどうかが隣のサンプルと変わる所) を黄色にする。
// 画面座標で判定するので線の太さは場所によらず一定。全解像度では 2px、半解像度では 1 サンプル (=2px)。
void renderRowsOutlined(int y0, int y1, int step) {
  auto* buf = static_cast<uint16_t*>(canvas.getBuffer());
  const uint16_t lon0 = view_lon_u16;
  const int reach = step == 1 ? 2 : 1;  // 何サンプル先まで比較するか
  const int n = screen_w / step;
  bool up[2][kMaxScreenW];              // up[k][i]: (k+1) サンプル上の行の判定
  int have_up = 0;
  for (int k = 0; k < reach; ++k) {
    const int yy = y0 - (k + 1) * step;
    if (yy < 0) break;
    for (int i = 0; i < n; ++i) up[k][i] = inSelected(geo[yy * screen_w + i * step], lon0);
    have_up = k + 1;
  }
  for (int y = y0; y < y1; y += step) {
    const uint32_t* grow = geo + y * screen_w;
    bool left1 = false, left2 = false;
    for (int i = 0; i < n; ++i) {
      const int x = i * step;
      const uint32_t g = grow[x];
      uint16_t c = shadePixel(g, lon0);
      const bool s = inSelected(g, lon0);
      bool edge = (i >= 1 && s != left1) || (have_up >= 1 && s != up[0][i]);
      if (reach == 2) edge |= (i >= 2 && s != left2) || (have_up >= 2 && s != up[1][i]);
      if (edge) c = kOutlineColor;
      left2 = left1;
      left1 = s;
      if (reach == 2) up[1][i] = up[0][i];
      up[0][i] = s;
      for (int dy = 0; dy < step && y + dy < y1; ++dy) {
        uint16_t* p = buf + (y + dy) * screen_w + x;
        for (int dx = 0; dx < step; ++dx) p[dx] = c;
      }
    }
    if (have_up < reach) ++have_up;
  }
}

void renderRows(int y0, int y1, int step) {
  if (selected_country) return renderRowsOutlined(y0, y1, step);
  auto* buf = static_cast<uint16_t*>(canvas.getBuffer());
  const uint16_t lon0 = view_lon_u16;
  if (step == 1) {
    for (int y = y0; y < y1; ++y) {
      const uint32_t* grow = geo + y * screen_w;
      uint16_t* row = buf + y * screen_w;
      for (int x = 0; x < screen_w; ++x) row[x] = shadePixel(grow[x], lon0);
    }
    return;
  }
  // step == 2: 1 サンプルを 2x2 ピクセルへ 32bit 書き込み 2 回で展開する (screen_w は偶数)。
  for (int y = y0; y < y1; y += 2) {
    const uint32_t* grow = geo + y * screen_w;
    auto* row0 = reinterpret_cast<uint32_t*>(buf + y * screen_w);
    auto* row1 = reinterpret_cast<uint32_t*>(buf + (y + 1) * screen_w);
    const bool has_row1 = y + 1 < y1;
    for (int x = 0; x < screen_w; x += 2) {
      const uint32_t c = shadePixel(grow[x], lon0);
      const uint32_t cc = c | (c << 16);
      row0[x >> 1] = cc;
      if (has_row1) row1[x >> 1] = cc;
    }
  }
}

// ---- 時刻表示 (画面下部。中央経線の経度から名目上の標準時を決める) ----
constexpr int kClockBandH = 60;  // 日付 + 時刻の 2 行。偶数 (CO5300 は偶数座標・偶数サイズで転送する)
constexpr int kClockPillW = 230;
int clock_band_y;  // 偶数
time_t clock_drawn_sec = -1;

void drawClock() {
  const time_t now = time(nullptr);
  const int32_t offset = selected_tz_valid ? ui::utcOffsetSeconds(selected_tz, now)
                                           : selected_fallback_offset;
  const std::string date = ui::formatDate(static_cast<int64_t>(now), offset);
  const std::string clock = ui::formatClock(static_cast<int64_t>(now), offset);
  const int cx = screen_w / 2;
  canvas.fillRoundRect(cx - kClockPillW / 2, clock_band_y, kClockPillW, kClockBandH, 20,
                       TFT_BLACK);
  canvas.setTextDatum(middle_center);
  canvas.setFont(&fonts::lgfxJapanGothic_20);
  canvas.setTextColor(TFT_LIGHTGREY);
  canvas.drawString(date.c_str(), cx, clock_band_y + 17);
  canvas.setFont(&fonts::lgfxJapanGothic_24);  // 等幅なので秒が変わっても文字がずれない
  canvas.setTextColor(TFT_WHITE);
  canvas.drawString(clock.c_str(), cx, clock_band_y + 42);
  clock_drawn_sec = now;
}

// 時刻の帯だけ描き直して転送する (帯は不透明なので地球の再描画は不要)。
void updateClockOnly() {
  drawClock();
  auto* buf = static_cast<const uint16_t*>(canvas.getBuffer());
  M5.Display.pushImage(0, clock_band_y, screen_w, kClockBandH,
                       reinterpret_cast<const lgfx::swap565_t*>(buf + clock_band_y * screen_w));
}

// 画面上部に選択中の国名 (日本語 + 英語) を出す。長い名前はフォントを小さくして収める。
void drawCountryLabel() {
  if (!selected_country) return;
  const uint8_t* rec = cnames + size_t(selected_country - 1) * texfmt::kNameRecordBytes;
  const char* ja = reinterpret_cast<const char*>(rec);
  const char* en = reinterpret_cast<const char*>(rec + texfmt::kNameJaBytes);
  constexpr int kMaxTextW = 250, kTop = 46, kH = 58;
  static const lgfx::IFont* ja_fonts[] = {&fonts::lgfxJapanGothicP_24, &fonts::lgfxJapanGothicP_20,
                                         &fonts::lgfxJapanGothicP_16};
  static const lgfx::IFont* en_fonts[] = {&fonts::lgfxJapanGothicP_16, &fonts::lgfxJapanGothicP_12};
  const lgfx::IFont* jf = ja_fonts[2];
  for (auto* f : ja_fonts) {
    canvas.setFont(f);
    if (canvas.textWidth(ja) <= kMaxTextW) { jf = f; break; }
  }
  const lgfx::IFont* ef = en_fonts[1];
  for (auto* f : en_fonts) {
    canvas.setFont(f);
    if (canvas.textWidth(en) <= kMaxTextW) { ef = f; break; }
  }
  canvas.setFont(jf);
  int w = canvas.textWidth(ja);
  canvas.setFont(ef);
  w = std::max(w, static_cast<int>(canvas.textWidth(en)));
  w = std::min(w + 28, kMaxTextW + 28);
  const int cx = screen_w / 2;
  canvas.fillRoundRect(cx - w / 2, kTop, w, kH, 20, TFT_BLACK);
  canvas.setTextDatum(middle_center);
  canvas.setFont(jf);
  canvas.setTextColor(TFT_YELLOW);
  canvas.drawString(ja, cx, kTop + 20);
  canvas.setFont(ef);
  canvas.setTextColor(TFT_LIGHTGREY);
  canvas.drawString(en, cx, kTop + 43);
}

void renderFrame(int step) {
  const uint32_t t0 = micros();
  ensureGeo(step);
  const uint32_t t1 = micros();
  view_lon_u16 = earth::lonToU16(view.centerLon());
  runParallel(renderRows, step);
  drawCountryLabel();
  if (selected_country) drawClock();  // 日時は国を選んでいる間だけ
  const uint32_t t2 = micros();
  canvas.pushSprite(0, 0);
#if EARTH_DEBUG
  Serial.printf("[frame] step=%d geo=%luus render=%luus push=%luus\n", step,
                (unsigned long)(t1 - t0), (unsigned long)(t2 - t1),
                (unsigned long)(micros() - t2));
#else
  (void)t0, (void)t1, (void)t2;
#endif
}


// M5GFX は StopWatch で PSRAM 上のフレームバッファ経由表示 (Panel_AMOLED_Framebuffer) を使う。
// このアプリは毎フレーム全画面を自前のキャンバスから送るので、フレームバッファへのコピーを省くため
// 内部の直接転送パネル (Panel_AMOLED) に差し替える。_panel は protected なので派生クラス経由で取り出す。
struct FbPanelAccess : lgfx::Panel_AMOLED_Framebuffer {
  static lgfx::Panel_AMOLED* directPanel(lgfx::Panel_AMOLED_Framebuffer* fb) {
    return static_cast<FbPanelAccess*>(fb)->_panel;
  }
};

void useDirectPanel() {
  if (M5.getBoard() != m5::board_t::board_M5StopWatch) return;
  auto* fb = static_cast<lgfx::Panel_AMOLED_Framebuffer*>(M5.Display.getPanel());
  if (auto* direct = FbPanelAccess::directPanel(fb)) M5.Display.setPanel(direct);
}

// ---- テクスチャ読み込み ----
// 天体の画像
const texfmt::BodyEntry* body_table = nullptr;  // 天体の目次 (flash をメモリマップ)
uint16_t body_count = 0;
const uint8_t* flash_base = nullptr;            // パーティション先頭に相当するアドレス
const esp_partition_t* earth_part = nullptr;
size_t earth_day_offset;
uint16_t earth_day_w, earth_day_h;
uint16_t* day_buf = nullptr;  // 昼の画像のバッファ。地球以外の天体の画像もここに展開する

bool loadTextures() {
  const esp_partition_t* part = esp_partition_find_first(
      ESP_PARTITION_TYPE_DATA, static_cast<esp_partition_subtype_t>(texfmt::kPartitionSubtype),
      texfmt::kPartitionLabel);
  if (!part) return false;
  texfmt::Header h;
  if (esp_partition_read(part, 0, &h, sizeof(h)) != ESP_OK) return false;
  if (!texfmt::isValid(h) || texfmt::bodyDataOffset(h) > part->size) return false;

  const size_t day_bytes = size_t(h.day_w) * h.day_h * 2;
  const size_t night_bytes = size_t(h.night_w) * h.night_h * 2;
  auto* day = static_cast<uint16_t*>(heap_caps_malloc(day_bytes, MALLOC_CAP_SPIRAM));
  auto* night = static_cast<uint16_t*>(heap_caps_malloc(night_bytes, MALLOC_CAP_SPIRAM));
  if (!day || !night) {
    Serial.printf("[earth] alloc failed free_psram=%u\n", (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    return false;
  }
  if (esp_partition_read(part, texfmt::dayOffset(h), day, day_bytes) != ESP_OK) return false;
  if (esp_partition_read(part, texfmt::nightOffset(h), night, night_bytes) != ESP_OK) return false;

  // 国番号マップと国名表は PSRAM に収まらないので flash をメモリマップして読む。
  // mmap の開始位置は 64KB 境界に揃える必要がある。
  const size_t cstart = texfmt::cmapOffset(h);
  const size_t aligned = cstart & ~size_t(SPI_FLASH_MMU_PAGE_SIZE - 1);
  const void* mapped;
  spi_flash_mmap_handle_t handle;
  const esp_err_t merr = esp_partition_mmap(part, aligned, part->size - aligned,
                                            SPI_FLASH_MMAP_DATA, &mapped, &handle);
  if (merr != ESP_OK) {
    Serial.printf("[earth] mmap failed: %s size=%u\n", esp_err_to_name(merr),
                  (unsigned)(part->size - aligned));
    return false;
  }
  cmap = static_cast<const uint8_t*>(mapped) + (cstart - aligned);
  cnames = cmap + size_t(h.cmap_w) * h.cmap_h;
  cmap_w = h.cmap_w;
  cmap_h = h.cmap_h;
  country_count = h.country_count;
  tzmap = cmap + (texfmt::tzmapOffset(h) - cstart);
  tz_rules = reinterpret_cast<const char*>(cmap + (texfmt::tzRulesOffset(h) - cstart));
  tzmap_w = h.tzmap_w;
  tzmap_h = h.tzmap_h;
  tz_count = h.tz_count;
  body_table = reinterpret_cast<const texfmt::BodyEntry*>(cmap + (texfmt::bodyTableOffset(h) - cstart));
  body_count = h.body_count;
  flash_base = cmap - cstart;  // パーティション先頭に相当するアドレス
  earth_part = part;
  earth_day_offset = texfmt::dayOffset(h);
  earth_day_w = h.day_w;
  earth_day_h = h.day_h;
  day_buf = day;

  day_tex = {h.day_w, h.day_h, day};
  night_tex = {h.night_w, h.night_h, night};
  return true;
}

// 天体を切り替える。昼の画像のバッファに、地球なら flash から読み直し、それ以外は JPEG を展開する。
bool loadBodyTexture(earth::Body body) {
  if (body == earth::Body::Earth) {
    if (esp_partition_read(earth_part, earth_day_offset, day_buf,
                           size_t(earth_day_w) * earth_day_h * 2) != ESP_OK) {
      return false;
    }
    day_tex = {earth_day_w, earth_day_h, day_buf};
    return true;
  }
  const int idx = static_cast<int>(body) - 1;
  if (idx >= body_count) return false;
  texfmt::BodyEntry e;
  std::memcpy(&e, &body_table[idx], sizeof(e));
  if (size_t(e.w) * e.h > size_t(earth_day_w) * earth_day_h ||
      size_t(e.offset) + e.size > earth_part->size) {
    return false;
  }
  LGFX_Sprite tmp;
  tmp.setColorDepth(16);
  tmp.setBuffer(day_buf, e.w, e.h, 16);
  if (!tmp.drawJpg(flash_base + e.offset, e.size, 0, 0)) return false;
  // M5GFX のスプライトはバイトスワップした RGB565 なので、ネイティブの並びに戻す。
  const size_t n = size_t(e.w) * e.h;
  for (size_t i = 0; i < n; ++i) day_buf[i] = __builtin_bswap16(day_buf[i]);
  day_tex = {e.w, e.h, day_buf};
  return true;
}

void halt(const char* msg) {
  Serial.printf("[earth] %s\n", msg);
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setTextDatum(middle_center);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.setTextSize(2);
  M5.Display.drawString(msg, screen_w / 2, screen_h / 2);
  for (;;) delay(1000);
}

// ---- 時刻 (RTC は UTC で保持) ----
enum class NtpState { Idle, Connecting, Syncing, Done };
NtpState ntp_state = NtpState::Idle;
uint32_t ntp_started_ms;
bool ntp_ok = false;  // 直近の同期が成功したか

void startWifiSync(const wifisetup::Credentials& c) {
  WiFi.mode(WIFI_STA);
  WiFi.begin(c.ssid.c_str(), c.password.c_str());
  ntp_state = NtpState::Connecting;
  ntp_ok = false;
  ntp_started_ms = millis();
}

void startTimeSync() {
  setenv("TZ", "UTC0", 1);
  tzset();
  if (M5.Rtc.isEnabled()) M5.Rtc.setSystemTimeFromRtc();
  wifisetup::Credentials c;
  if (wifisetup::load(c)) startWifiSync(c);
}

bool timeSyncBusy() {
  return ntp_state == NtpState::Connecting || ntp_state == NtpState::Syncing;
}

void finishWifi() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  ntp_state = NtpState::Done;
}

// 時刻が更新されたら true。
bool pollTimeSync() {
  switch (ntp_state) {
    case NtpState::Connecting:
      if (WiFi.status() == WL_CONNECTED) {
        configTzTime("UTC0", "ntp.nict.jp", "pool.ntp.org", "time.google.com");
        ntp_state = NtpState::Syncing;
      }
      break;
    case NtpState::Syncing: {
      struct tm t;
      if (getLocalTime(&t, 0) && t.tm_year + 1900 >= 2025) {
        if (M5.Rtc.isEnabled()) M5.Rtc.setDateTime(&t);
        Serial.printf("[earth] NTP synced: %ld\n", (long)time(nullptr));
        ntp_ok = true;
        finishWifi();
        return true;
      }
      break;
    }
    default:
      return false;
  }
  if (millis() - ntp_started_ms > kNtpTimeoutMs) {
    Serial.println("[earth] NTP timeout");
    finishWifi();
  }
  return false;
}

// ---- 電源ボタン ----
// StopWatch の電源ボタンは電源 IC (M5PM1, I2C 0x6E) につながっている。M5Unified はボタンの
// クリック割り込みで BtnPWR を作るが、この個体では単押しを取りこぼすため、ボタン状態レジスタ
// (0x48: bit7 = 前回読んでから押された (読むと消える), bit0 = 押している) を直接読む。
constexpr uint8_t kPm1Addr = 0x6E;
constexpr uint8_t kPm1RegBtnStatus = 0x48;
constexpr uint32_t kPowerButtonPollMs = 50;

bool powerButtonPressed(uint32_t now) {
  static uint32_t last_poll = 0;
  if (M5.getBoard() != m5::board_t::board_M5StopWatch || now - last_poll < kPowerButtonPollMs) {
    return false;
  }
  last_poll = now;
  const uint8_t st = M5.In_I2C.readRegister8(kPm1Addr, kPm1RegBtnStatus, 100000);
  return (st & 0x81) != 0;
}

// 電源を入れたときのボタン押下が残っているので、起動時に一度読んで消しておく。
void clearPowerButton() {
  if (M5.getBoard() == m5::board_t::board_M5StopWatch) {
    M5.In_I2C.readRegister8(kPm1Addr, kPm1RegBtnStatus, 100000);
  }
}

// ---- 操作 ----
float vel_lat = 0, vel_lon = 0;  // 慣性回転の速度 (度/秒)
int auto_rotate_level = 0;  // 0: 停止、n: 2^(n-1) 倍速

void setZoom(float z) {
  zoom = z < 1.0f ? 1.0f : (z > kMaxZoom ? kMaxZoom : z);
  globe_r = globe_base_r * zoom;
  geo_step = 0;  // 幾何テーブルは半径に依存するので作り直す
}

// 画面座標 (px) の地点のテクスチャ座標。地球の外なら false。
bool screenToUV(int px, int py, float& u, float& v) {
  earth::Vec3 w;
  const float nx = (px + 0.5f - globe_cx) / globe_r, ny = (globe_cy - (py + 0.5f)) / globe_r;
  if (!view.screenToWorld(nx, ny, w)) return false;
  earth::worldToUV(w, u, v);
  return true;
}

// 画面座標 (px) の地点の国番号。地球の外や海なら 0。
uint8_t pickCountry(int px, int py) {
  float u, v;
  if (!screenToUV(px, py, u, v)) return 0;
  const uint8_t id = cmap[int(v * cmap_h) * cmap_w + int(u * cmap_w)];
  return id <= country_count ? id : 0;
}

// 画面座標 (px) の地点のタイムゾーン番号。地球の外や海なら 0。
uint8_t pickTimezone(int px, int py) {
  float u, v;
  if (!screenToUV(px, py, u, v)) return 0;
  const uint8_t id = tzmap[int(v * tzmap_h) * tzmap_w + int(u * tzmap_w)];
  return id <= tz_count ? id : 0;
}

// タップ地点 (付近の陸) のタイムゾーンを選ぶ。複数のタイムゾーンを持つ国でも地点ごとの時刻になる。
void selectTimezoneAt(int px, int py) {
  const uint8_t id = ui::nearestHit(px, py, kTapRadiusPx, kTapProbeStepPx, pickTimezone);
  selected_tz_valid =
      id && ui::parsePosixTz(tz_rules + size_t(id - 1) * texfmt::kTzRuleBytes, selected_tz);
  float u, v;
  const float lon = screenToUV(px, py, u, v) ? u * 360.0f - 180.0f : view.centerLon();
  selected_fallback_offset = ui::nominalUtcOffsetHours(lon) * 3600;
}

// 初期表示: 赤道上で、地球は東京の経度、他の天体は経度 0 を正面にする。
void resetView() {
  view.setCenter(kHomeLat, isEarth() ? kHomeLon : 0.0f);
}

void rotateBy(float dlat, float dlon) {
  float lat = view.centerLat() + dlat;
  if (lat > 89.0f) lat = 89.0f;
  if (lat < -89.0f) lat = -89.0f;
  view.setCenter(lat, view.centerLon() + dlon);
}


// ---- メニュー / Wi-Fi 設定画面 ----
enum class Mode { Globe, Menu, Bodies, Portal, Connecting, Result };
Mode mode = Mode::Globe;
uint32_t result_shown_ms;
ui::LongPressDetector long_press(kLongPressMs, kLongPressTolerancePx);
ui::DragAxisLock drag_lock(kDragAxisDecidePx);

using Button = ui::Rect;
constexpr int kButtonHitMarginPx = 16;  // ボタンの枠からこの距離までのタップも受け付ける

// メニュー類の画面でのタップ。指が少し滑ってもよいよう、離した時点で「押し始めた位置」を返す。
// 画面に入る前から触れていた指 (メニューを開いた長押しなど) を離したときは反応しない。
bool screen_touch_armed = false;

bool screenTap(const m5::touch_detail_t& t, int& x, int& y) {
  if (t.wasPressed()) screen_touch_armed = true;
  if (!t.wasReleased() || !screen_touch_armed) return false;
  screen_touch_armed = false;
  x = t.base_x;
  y = t.base_y;
  return true;
}

// buttons のうちタップされたものの番号。なければ -1。
int tappedButton(const m5::touch_detail_t& t, std::initializer_list<const Button*> buttons) {
  int x, y;
  if (!screenTap(t, x, y)) return -1;
  Button rects[16];
  int n = 0;
  for (const Button* b : buttons) rects[n++] = *b;
  return ui::hitButton(rects, n, x, y, kButtonHitMarginPx);
}
// 丸い画面に収まる位置に置く (中心 234, 半径 234 想定。実際の値は画面サイズから計算)。
Button btn_wifi, btn_night, btn_body, btn_close, btn_cancel;
Button btn_bodies[earth::kBodyCount], btn_back;
const char* const kBodyNames[earth::kBodyCount] = {"地球", "月",   "水星",   "金星",  "火星",
                                                   "木星", "土星", "天王星", "海王星"};

void layoutButtons() {
  const int cx = screen_w / 2;
  btn_wifi = {cx - 130, 150, 260, 52};
  btn_night = {cx - 130, 210, 260, 52};
  btn_body = {cx - 130, 270, 260, 52};
  btn_close = {cx - 130, 330, 260, 52};
  // 天体の選択画面: 3x3 に並べる
  for (int i = 0; i < earth::kBodyCount; ++i) {
    btn_bodies[i] = {cx - 196 + (i % 3) * 134, 125 + (i / 3) * 65, 124, 54};
  }
  btn_back = {cx - 80, 335, 160, 50};
  btn_cancel = {cx - 80, screen_h - 82, 160, 46};
}

void drawButton(const Button& b, const char* label, uint16_t color) {
  canvas.fillRoundRect(b.x, b.y, b.w, b.h, b.h / 2, color);
  canvas.setTextColor(TFT_WHITE);
  canvas.drawString(label, b.x + b.w / 2, b.y + b.h / 2);
}

void beginScreen() {
  screen_touch_armed = false;
  canvas.fillScreen(TFT_BLACK);
  canvas.setTextDatum(middle_center);
  canvas.setFont(&fonts::lgfxJapanGothic_24);
  canvas.setTextColor(TFT_WHITE);
}

void showMessage(const char* line1, const char* line2 = nullptr) {
  beginScreen();
  const int cy = screen_h / 2;
  canvas.drawString(line1, screen_w / 2, line2 ? cy - 20 : cy);
  if (line2) {
    canvas.setFont(&fonts::lgfxJapanGothic_20);
    canvas.setTextColor(TFT_LIGHTGREY);
    canvas.drawString(line2, screen_w / 2, cy + 20);
  }
  canvas.pushSprite(0, 0);
}

constexpr uint32_t kMenuRefreshMs = 5000;
uint32_t menu_drawn_ms = 0;

void enterMenu() {
  mode = Mode::Menu;
  vel_lat = vel_lon = 0;
  beginScreen();
  const int cx = screen_w / 2;
  canvas.setFont(&fonts::lgfxJapanGothic_28);
  canvas.drawString("メニュー", cx, 70);
  canvas.setFont(&fonts::lgfxJapanGothic_20);
  canvas.setTextColor(TFT_LIGHTGREY);
  // Wi-Fi は SSID を出さず、無線が動いているか (時刻同期中など) だけを示す
  canvas.drawString(WiFi.getMode() != WIFI_OFF ? "Wi-Fi: ON" : "Wi-Fi: OFF", cx, 103);
  // 電池: 残量 (取得できなければ「不明」) と充電中かどうか
  const int32_t level = M5.Power.getBatteryLevel();
  String battery = "電池: " + (level >= 0 ? String(level) + "%" : String("不明"));
  if (M5.Power.isCharging()) battery += " (充電中)";
  canvas.setTextColor(level >= 0 && level <= 20 && !M5.Power.isCharging() ? TFT_ORANGE
                                                                          : TFT_LIGHTGREY);
  canvas.drawString(battery, cx, 128);
  canvas.setTextColor(TFT_WHITE);
  menu_drawn_ms = millis();
  canvas.setFont(&fonts::lgfxJapanGothic_24);
  drawButton(btn_wifi, "Wi-Fi 設定", 0x2A7F);   // 青
  drawButton(btn_night, show_night ? "夜表示: あり" : "夜表示: なし", show_night ? 0x2A7F : 0xC300);
  drawButton(btn_body, (String("天体: ") + kBodyNames[static_cast<int>(current_body)]).c_str(),
             0x2A7F);
  drawButton(btn_close, "閉じる", 0x4208);      // 灰
  canvas.pushSprite(0, 0);
}

void enterGlobe() {
  mode = Mode::Globe;
  renderFrame(1);
}

void enterBodies() {
  mode = Mode::Bodies;
  beginScreen();
  const int cx = screen_w / 2;
  canvas.setFont(&fonts::lgfxJapanGothic_28);
  canvas.drawString("天体", cx, 88);
  canvas.setFont(&fonts::lgfxJapanGothic_24);
  for (int i = 0; i < earth::kBodyCount; ++i) {
    const bool cur = i == static_cast<int>(current_body);
    drawButton(btn_bodies[i], kBodyNames[i], cur ? 0x0480 : 0x2A7F);  // 選択中は緑
  }
  drawButton(btn_back, "戻る", 0x4208);
  canvas.pushSprite(0, 0);
}

void enterPortal() {
  mode = Mode::Portal;
  if (timeSyncBusy()) finishWifi();
  showMessage("準備中…", "周辺の Wi-Fi を検索しています");
  wifisetup::startPortal();

  beginScreen();
  const int cx = screen_w / 2;
  canvas.drawString("Wi-Fi 設定", cx, 62);
  const std::string payload =
      ui::wifiQrPayload(wifisetup::apSsid().c_str(), wifisetup::apPassword().c_str());
  constexpr int kQr = 190;
  canvas.fillRect(cx - kQr / 2 - 8, 88, kQr + 16, kQr + 16, TFT_WHITE);  // QR の余白
  canvas.qrcode(payload.c_str(), cx - kQr / 2, 96, kQr);
  canvas.setFont(&fonts::lgfxJapanGothic_20);
  canvas.drawString("スマホで QR を読み取り、", cx, 316);
  canvas.drawString("開いたページで設定", cx, 342);
  canvas.setTextColor(TFT_LIGHTGREY);
  canvas.setFont(&fonts::lgfxJapanGothic_16);
  canvas.drawString(wifisetup::apSsid() + "  pass: " + wifisetup::apPassword(), cx, 370);
  canvas.setFont(&fonts::lgfxJapanGothic_20);
  drawButton(btn_cancel, "キャンセル", 0x4208);
  canvas.pushSprite(0, 0);
}

void showResult(const char* line1, const char* line2) {
  mode = Mode::Result;
  result_shown_ms = millis();
  showMessage(line1, line2);
}

void loopMenu(const m5::touch_detail_t& t) {
  if (M5.BtnA.wasClicked()) return enterGlobe();
  // 電池の表示を定期的に更新する (指が触れている間は描き直さない)
  if (!t.isPressed() && millis() - menu_drawn_ms > kMenuRefreshMs) {
    const bool armed = screen_touch_armed;
    enterMenu();
    screen_touch_armed = armed;
  }
  switch (tappedButton(t, {&btn_wifi, &btn_night, &btn_body, &btn_close})) {
    case 0:
      return enterPortal();
    case 1:
      show_night = !show_night;
      saveSettings();
      initLuts();
      return enterMenu();  // ボタン表示を更新
    case 2:
      return enterBodies();
    case 3:
      return enterGlobe();
  }
}

void loopBodies(const m5::touch_detail_t& t) {
  if (M5.BtnA.wasClicked()) return enterMenu();
  const int hit = tappedButton(t, {&btn_bodies[0], &btn_bodies[1], &btn_bodies[2], &btn_bodies[3],
                                   &btn_bodies[4], &btn_bodies[5], &btn_bodies[6], &btn_bodies[7],
                                   &btn_bodies[8], &btn_back});
  if (hit == earth::kBodyCount) return enterMenu();
  if (hit >= 0) {
    const int i = hit;
    const auto body = static_cast<earth::Body>(i);
    if (body != current_body) {
      showMessage("読み込み中…", kBodyNames[i]);
      if (!loadBodyTexture(body)) {
        loadBodyTexture(current_body);  // 失敗したら元に戻す
        return showResult("読み込めませんでした", kBodyNames[i]);
      }
      current_body = body;
      saveSettings();
      selected_country = 0;  // 国と日時の表示は地球だけ
      resetView();
      updateSun();
    }
    return enterGlobe();
  }
}

void loopPortal(const m5::touch_detail_t& t) {
  if (M5.BtnA.wasClicked() || tappedButton(t, {&btn_cancel}) == 0) {
    wifisetup::stopPortal();
    return enterGlobe();
  }
  wifisetup::Credentials c;
  if (wifisetup::pollPortal(c)) {
    delay(500);  // 「保存しました」ページの送信を終えてから AP を止める
    wifisetup::save(c);
    wifisetup::stopPortal();
    startWifiSync(c);
    mode = Mode::Connecting;
    showMessage("接続中…", c.ssid.c_str());
  }
}

void loopConnecting() {
  if (pollTimeSync()) {
    updateSun();
    return showResult("接続しました", "時刻を同期しました");
  }
  if (ntp_state == NtpState::Done && !ntp_ok) {
    showResult("接続できませんでした", "長押しメニューから再設定できます");
  }
}

void loopResult(const m5::touch_detail_t& t, uint32_t now) {
  int x, y;
  if (screenTap(t, x, y) || now - result_shown_ms > kResultShowMs) enterGlobe();
}

}  // namespace

void setup() {
  Serial.begin(115200);
#if EARTH_DEBUG
  delay(1500);  // USB CDC の再接続を待ち、起動ログを取りこぼさないようにする
#endif
  auto cfg = M5.config();
  M5.begin(cfg);
  useDirectPanel();
  M5.Touch.setFlickThresh(kTapMovePx);
  M5.Touch.setHoldThresh(kTapMaxMs);
  screen_w = M5.Display.width();
  screen_h = M5.Display.height();
  globe_cx = screen_w / 2.0f;
  globe_cy = screen_h / 2.0f;
  globe_base_r = (screen_w < screen_h ? screen_w : screen_h) / 2.0f;
  setZoom(1);

  M5.Display.fillScreen(TFT_BLACK);
  if (screen_w % 2) halt("Odd screen width");  // renderRows の 32bit 書き込みの前提
  if (!loadTextures()) halt("No texture data");

  canvas.setPsram(true);
  canvas.setColorDepth(16);
  if (!canvas.createSprite(screen_w, screen_h)) halt("Sprite alloc failed");
  geo = static_cast<uint32_t*>(
      heap_caps_malloc(sizeof(uint32_t) * screen_w * screen_h, MALLOC_CAP_SPIRAM));
  if (!geo) halt("Geo alloc failed");

  job_start = xSemaphoreCreateBinary();
  job_done = xSemaphoreCreateBinary();
  xTaskCreatePinnedToCore(workerLoop, "render", 8192, nullptr, 5, nullptr, 0);

  layoutButtons();
  clearPowerButton();
  clock_band_y = (screen_h - 100) & ~1;
  loadSettings();
  if (!isEarth() && !loadBodyTexture(current_body)) current_body = earth::Body::Earth;
  initLuts();
  startTimeSync();
  resetView();
  updateSun();
  renderFrame(1);
  Serial.printf("[earth] ready %dx%d time=%ld\n", screen_w, screen_h, (long)time(nullptr));
}

void loop() {
  M5.update();
  const uint32_t now = millis();
  static uint32_t last_frame_ms = now, last_move_ms = 0, last_full_ms = now;
  static bool full_res_pending = false;
  const float dt = (now - last_frame_ms) / 1000.0f;
  last_frame_ms = now;
  const auto t = M5.Touch.getDetail();

  // 左下の電源ボタンを押したら、どの画面でも電源を切る。
  if (powerButtonPressed(now)) {
    showMessage("電源を切ります");
    delay(800);
    M5.Display.fillScreen(TFT_BLACK);
    M5.Power.powerOff();
  }

  switch (mode) {
    case Mode::Globe:
      break;
    case Mode::Menu:
      return loopMenu(t);
    case Mode::Bodies:
      return loopBodies(t);
    case Mode::Portal:
      return loopPortal(t);
    case Mode::Connecting:
      return loopConnecting();
    case Mode::Result:
      return loopResult(t, now);
  }

  const bool zooming = M5.BtnB.isPressed();  // BtnB を押している間のドラッグは拡大縮小
  if (long_press.update(t.isPressed() && !zooming, t.x, t.y, now)) return enterMenu();

  bool moved = false;
  const float deg_per_px = 57.2958f / globe_r;
  if (t.wasPressed()) vel_lat = vel_lon = 0;
  int dx, dy;
  // 動き始めの方向で東西 (横) か南北 (縦) に軸を固定する。
  drag_lock.update(t.isPressed() && !zooming, t.deltaX(), t.deltaY(), dx, dy);
  if (zooming) {
    vel_lat = vel_lon = 0;
    const int zdy = t.isPressed() ? t.deltaY() : 0;
    if (zdy) {
      setZoom(zoom * exp2f(-zdy / kZoomPxPerDouble));  // 上 (dy < 0) で拡大
      moved = true;
    }
  } else if (t.isPressed()) {
    // M5Unified は素早い移動を flick、長押し後の移動を drag と区別するので、移動量で判定する。
    if (dx || dy) {
      // 指の動きに地表が追従する向き。
      const float dlon = -dx * deg_per_px, dlat = dy * deg_per_px;
      rotateBy(dlat, dlon);
      if (dt > 0) {
        vel_lon = dlon / dt;
        vel_lat = dlat / dt;
      }
      moved = true;
    }
  } else if (t.wasClicked() && isEarth()) {
    // 国を選んでいる間のタップは解除だけ。選んでいなければタップ地点 (付近) の国を選ぶ。
    const uint8_t id = selected_country
                           ? 0
                           : ui::nearestHit(t.x, t.y, kTapRadiusPx, kTapProbeStepPx, pickCountry);
    if (id != selected_country) {
      selected_country = id;
      if (id) selectTimezoneAt(t.x, t.y);
      full_res_pending = true;
      last_move_ms = 0;  // すぐに描き直す
    }
  } else if (fabsf(vel_lat) > kInertiaStopDegPerSec || fabsf(vel_lon) > kInertiaStopDegPerSec) {
    const float decay = powf(kInertiaDecayPerSec, dt);
    vel_lat *= decay;
    vel_lon *= decay;
    rotateBy(vel_lat * dt, vel_lon * dt);
    moved = true;
  }

  // 上部の 2 ボタン (BtnA / BtnB) 同時押しで初期位置に戻す。押し続けても 1 回だけ。
  // BtnA 単独押しで自動回転の速さを OFF → 1x → 2x → 4x → 8x → OFF と切り替える。同時押しの後に BtnA を離したときは単独押しとみなさない。
  static bool both_pressed = false, combo_used = false;
  const bool both = M5.BtnA.isPressed() && M5.BtnB.isPressed();
  if (both) combo_used = true;
  if (M5.BtnA.wasClicked() && !combo_used) {
    auto_rotate_level = (auto_rotate_level + 1) % (kAutoRotateMaxLevel + 1);
  }
  if (!M5.BtnA.isPressed() && !M5.BtnB.isPressed()) combo_used = false;
  if (both && !both_pressed) {
    auto_rotate_level = 0;
    vel_lat = vel_lon = 0;
    resetView();
    setZoom(1);
    moved = true;
  }
  both_pressed = both;

  if (auto_rotate_level > 0) {
    rotateBy(0, kAutoRotateDegPerSec * (1 << (auto_rotate_level - 1)) * dt);
    moved = true;
  }

  if (pollTimeSync()) {
    updateSun();
    full_res_pending = true;
  }

  if (moved) {
    renderFrame(2);  // 動いている間は半解像度で軽く
    last_move_ms = now;
    full_res_pending = true;
  } else if (full_res_pending && now - last_move_ms > kFullResDelayMs) {
    renderFrame(1);
    full_res_pending = false;
    last_full_ms = now;
  } else if (now - last_full_ms > kStaticRedrawMs) {
    updateSun();
    renderFrame(1);
    last_full_ms = now;
  } else if (selected_country && time(nullptr) != clock_drawn_sec) {
    updateClockOnly();
  } else {
    delay(10);
  }
}
