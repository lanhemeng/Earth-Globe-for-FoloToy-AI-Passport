#include "wifi_setup.h"

#include <DNSServer.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_random.h>

#include <memory>
#include <string>
#include <vector>

#include "ui_core.h"

namespace wifisetup {

namespace {

constexpr const char* kNvsNamespace = "wifi";
const IPAddress kApIp(192, 168, 4, 1);

String ap_ssid, ap_password;
std::vector<String> scanned_ssids;
std::unique_ptr<WebServer> server;
std::unique_ptr<DNSServer> dns;
bool submitted = false;
Credentials submitted_creds;

String esc(const String& s) { return String(ui::htmlEscape(s.c_str()).c_str()); }

void sendPage(const String& body) {
  String html =
      "<!doctype html><html lang=ja><head><meta charset=utf-8>"
      "<meta name=viewport content='width=device-width,initial-scale=1'>"
      "<title>EarthGlobe Wi-Fi 設定</title><style>"
      "body{font-family:sans-serif;max-width:420px;margin:24px auto;padding:0 16px;"
      "background:#0b1020;color:#e8ecf4}"
      "h1{font-size:1.3em}label{display:block;margin:16px 0 4px}"
      "input,button{width:100%;box-sizing:border-box;font-size:1.1em;padding:10px;"
      "border-radius:8px;border:1px solid #445}"
      "button{margin-top:20px;background:#3b82f6;color:#fff;border:none}"
      "p.note{color:#9aa3b5;font-size:.9em}</style></head><body>";
  html += body;
  html += "</body></html>";
  server->send(200, "text/html; charset=utf-8", html);
}

void handleRoot() {
  String body = "<h1>Wi-Fi 設定</h1><form method=post action=/save>";
  body += "<label for=s>ネットワーク名 (SSID)</label>";
  body += "<input id=s name=ssid list=ssids required autocomplete=off>";
  body += "<datalist id=ssids>";
  for (const auto& s : scanned_ssids) body += "<option value=\"" + esc(s) + "\">";
  body += "</datalist>";
  body += "<label for=p>パスワード</label><input id=p name=password type=password>";
  body += "<button type=submit>保存して接続</button></form>";
  body += "<p class=note>2.4GHz の Wi-Fi のみ対応。入力欄をタップすると近くのネットワークが候補に出ます。</p>";
  sendPage(body);
}

void handleSave() {
  const String ssid = server->arg("ssid");
  if (ssid.isEmpty() || ssid.length() > 32 || server->arg("password").length() > 64) {
    server->send(400, "text/plain; charset=utf-8", "SSID またはパスワードが不正です");
    return;
  }
  submitted_creds = {ssid, server->arg("password")};
  submitted = true;
  sendPage("<h1>保存しました</h1><p>デバイスが「" + esc(ssid) +
           "」に接続します。結果はデバイスの画面で確認してください。</p>");
}

// OS の接続確認 URL などを含め、未知のリクエストはすべて設定ページへ誘導する。
void handleNotFound() {
  server->sendHeader("Location", "http://192.168.4.1/", true);
  server->send(302, "text/plain", "");
}

String randomDigits(int n) {
  String s;
  for (int i = 0; i < n; ++i) s += static_cast<char>('0' + esp_random() % 10);
  return s;
}

}  // namespace

bool load(Credentials& out) {
  Preferences prefs;
  if (!prefs.begin(kNvsNamespace, true)) return false;
  out.ssid = prefs.getString("ssid", "");
  out.password = prefs.getString("pass", "");
  prefs.end();
  return !out.ssid.isEmpty();
}

void save(const Credentials& c) {
  Preferences prefs;
  prefs.begin(kNvsNamespace, false);
  prefs.putString("ssid", c.ssid);
  prefs.putString("pass", c.password);
  prefs.end();
}

void startPortal() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_STA);
  scanned_ssids.clear();
  const int n = WiFi.scanNetworks();
  for (int i = 0; i < n; ++i) {
    const String s = WiFi.SSID(i);
    if (s.isEmpty()) continue;
    bool dup = false;
    for (const auto& e : scanned_ssids) dup |= (e == s);
    if (!dup) scanned_ssids.push_back(s);
  }
  WiFi.scanDelete();

  uint8_t mac[6];
  WiFi.macAddress(mac);
  char name[32];
  snprintf(name, sizeof(name), "EarthGlobe-%02X%02X", mac[4], mac[5]);
  ap_ssid = name;
  ap_password = randomDigits(8);

  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(kApIp, kApIp, IPAddress(255, 255, 255, 0));
  WiFi.softAP(ap_ssid.c_str(), ap_password.c_str());

  dns.reset(new DNSServer());
  dns->start(53, "*", kApIp);
  server.reset(new WebServer(80));
  server->on("/", HTTP_GET, handleRoot);
  server->on("/save", HTTP_POST, handleSave);
  server->onNotFound(handleNotFound);
  server->begin();
  submitted = false;
}

void stopPortal() {
  if (server) server->stop();
  if (dns) dns->stop();
  server.reset();
  dns.reset();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
}

bool pollPortal(Credentials& out) {
  if (!server) return false;
  dns->processNextRequest();
  server->handleClient();
  if (!submitted) return false;
  submitted = false;
  out = submitted_creds;
  return true;
}

const String& apSsid() { return ap_ssid; }
const String& apPassword() { return ap_password; }

}  // namespace wifisetup
