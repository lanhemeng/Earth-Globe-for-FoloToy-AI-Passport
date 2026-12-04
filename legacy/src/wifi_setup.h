#pragma once
// Wi-Fi 接続情報の保存と、スマホから設定するためのキャプティブポータル。
#include <Arduino.h>

namespace wifisetup {

struct Credentials {
  String ssid;
  String password;
};

// NVS に保存された接続情報。未設定なら false。
bool load(Credentials& out);
void save(const Credentials& c);

// 周辺の SSID をスキャンしてから、デバイスをアクセスポイントにして設定ページを公開する。
// スキャンに数秒かかる (ブロッキング)。
void startPortal();
void stopPortal();
// 毎フレーム呼ぶ。設定ページで保存されたら out に入れて true を返す。
bool pollPortal(Credentials& out);

// ポータル実行中のアクセスポイント名とパスワード (毎回ランダム)。
const String& apSsid();
const String& apPassword();

}  // namespace wifisetup
