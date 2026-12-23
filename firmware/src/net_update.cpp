#include "net_update.h"

#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Preferences.h>
#include <Update.h>
#include <WiFi.h>

#include <mutex>

#include "fw_version.h"
#include "github_roots.h"

// A TLS connection to GitHub needs about 45 kB of memory in one piece. With Bluetooth running the C3
// does not have that, and switching Bluetooth off and on while running is not reliable. So GitHub is
// only contacted right after a start, before Bluetooth is switched on: at every start, and when the
// user asks (the bridge restarts to do it).

namespace netupd {

static const char* DOWNLOAD = "https://github.com/" GH_REPO "/releases/latest/download/";
static const uint32_t PROBE_OK_MS = 5 * 60000, PROBE_FAIL_MS = 60000;
enum : uint8_t { MODE_NORMAL = 0, MODE_CHECK = 1, MODE_INSTALL = 2 };

static std::mutex lock;  // the internet probe runs in its own task
static TaskHandle_t task = nullptr;
static int inet = -1;  // -1 not known yet, 0 no, 1 yes
static String latest, error;
static uint32_t checkedAt = 0, probedAt = 0;
static bool checked = false, wasSta = false;
static uint8_t requested = MODE_NORMAL;
static uint32_t requestedAt = 0;

static uint8_t readMode() {
  Preferences p;
  p.begin("netupd", false);
  uint8_t m = p.getUChar("mode", MODE_NORMAL);
  if (m != MODE_NORMAL) p.putUChar("mode", MODE_NORMAL);  // once only, so a failure cannot loop
  p.end();
  return m;
}

uint8_t pending() {
  Preferences p;
  p.begin("netupd", true);
  uint8_t m = p.getUChar("mode", MODE_NORMAL);
  p.end();
  return m;
}

State state() {
  std::lock_guard<std::mutex> g(lock);
  State s;
  s.inet = inet;
  if (checked) {
    snprintf(s.latest, sizeof(s.latest), "%s", latest.c_str());
    s.newer = compareVersions(latest.c_str(), FW_VERSION) > 0;
    s.ageS = (millis() - checkedAt) / 1000;
  }
  snprintf(s.err, sizeof(s.err), "%s", error.c_str());
  return s;
}

static void writeMode(uint8_t m) {
  Preferences p;
  p.begin("netupd", false);
  p.putUChar("mode", m);
  p.end();
}

static bool open(HTTPClient& http, NetworkClientSecure& tls, const String& url, String& err) {
  // The framework's built-in bundle rejects github.com's chain (it checks only the top certificate
  // the server sends, a cross-signed one), so the roots are given here instead
  tls.setCACert(GITHUB_ROOTS);
  tls.setTimeout(20);
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);  // GitHub sends release files from another host
  http.setTimeout(20000);
  http.setUserAgent("victron-wifi-bridge");
  if (!http.begin(tls, url)) {
    err = "Could not open " + url;
    return false;
  }
  int code = http.GET();
  if (code == 200) return true;
  if (code == 404) {
    err = "No version found online";
  } else if (code < 0) {
    char tlsErr[100] = "";
    tls.lastError(tlsErr, sizeof(tlsErr));
    err = "No contact online (" + HTTPClient::errorToString(code) + (tlsErr[0] ? String(", ") + tlsErr : String("")) + ")";
  } else {
    err = "Online error " + String(code);
  }
  http.end();
  return false;
}

static bool fetchVersion(String& v, String& err) {
  NetworkClientSecure tls;
  HTTPClient http;
  if (!open(http, tls, String(DOWNLOAD) + "version.txt", err)) return false;
  v = http.getString();
  http.end();
  v.trim();
  bool good = v.length() > 0 && v.length() < 24;
  for (char c : v) good = good && (isalnum((unsigned char)c) || c == '.' || c == '-');
  if (!good) err = "The version file online is not valid";
  return good;
}

static void (*progressCb)(uint8_t, int, int, const char*) = nullptr;
static String installing;  // the version being downloaded
void onProgress(void (*cb)(uint8_t step, int done, int total, const char* version)) { progressCb = cb; }
static void progress(uint8_t step, int done = 0, int total = 0) {
  if (progressCb) progressCb(step, done, total, installing.c_str());
}

static bool download(String& err) {
  NetworkClientSecure tls;
  HTTPClient http;
  if (!open(http, tls, String(DOWNLOAD) + "victron-display-" BOARD_ID "-update.bin", err)) return false;
  int total = http.getSize();
  if (total <= 0) {
    http.end();
    err = "The file size was not given";
    return false;
  }
  if (!Update.begin(total)) {
    http.end();
    err = "The update does not fit: " + String(Update.errorString());
    return false;
  }
  NetworkClient* in = http.getStreamPtr();
  static uint8_t buf[2048];
  int done = 0;
  uint32_t lastData = millis();
  while (done < total && http.connected() && millis() - lastData < 20000) {
    size_t n = in->available();
    if (!n) {
      delay(5);
      continue;
    }
    n = in->readBytes(buf, min(n, sizeof(buf)));
    if (!n) continue;
    if (Update.write(buf, n) != n) break;
    done += n;
    lastData = millis();
    progress(2, done, total);
  }
  http.end();
  if (done != total || !Update.end(true)) {
    err = "Could not install: " + (Update.hasError() ? String(Update.errorString())
                                                     : "the download stopped at " + String(done * 100LL / total) + " %");
    Update.abort();
    return false;
  }
  return true;
}

void atStart(uint32_t waitMs) {
  uint8_t mode = readMode();
  uint32_t t0 = millis();
  progress(0);
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < waitMs) delay(100);
  if (WiFi.status() != WL_CONNECTED) {
    if (mode != MODE_NORMAL) error = "The display could not connect to the WiFi network.";
    return;
  }
  Serial.printf("Update: looking for a newer version (free memory %u kB)\n", (unsigned)(ESP.getMaxAllocHeap() / 1024));
  String v, err;
  progress(1);
  bool ok = fetchVersion(v, err);
  {
    std::lock_guard<std::mutex> g(lock);
    probedAt = millis();
    wasSta = true;
    if (ok) {
      latest = v;
      checked = true;
      checkedAt = millis();
      inet = 1;
    } else {
      error = err;
    }
  }
  Serial.printf("Update: %s\n", ok ? ("latest is " + v).c_str() : err.c_str());
  if (mode != MODE_INSTALL || !ok) return;
  if (compareVersions(v.c_str(), FW_VERSION) <= 0) {
    error = "There is no newer version online.";
    return;
  }
  Serial.printf("Update: installing %s\n", v.c_str());
  installing = v;
  progress(2, 0, 1);
  if (download(err)) {
    Serial.println("Update: installed, restarting");
    progress(3);
    delay(900);  // the screen says so
    ESP.restart();
  }
  error = err;
  Serial.printf("Update: %s\n", err.c_str());
}

static void probe(void*) {
  // DNS and a TCP connection to GitHub: proves internet with little memory
  NetworkClient c;
  bool ok = c.connect("github.com", 443, 4000) == 1;
  c.stop();
  {
    std::lock_guard<std::mutex> g(lock);
    inet = ok;
    probedAt = millis();
    task = nullptr;
  }
  vTaskDelete(nullptr);
}

void service(bool sta) {
  uint32_t now = millis();
  std::lock_guard<std::mutex> g(lock);
  if (requested && now - requestedAt > 800) {  // after the web page got its answer
    writeMode(requested);
    ESP.restart();
  }
  if (!sta) {
    inet = 0;  // only our own network: certainly no internet
    wasSta = false;
    return;
  }
  if (!wasSta) {
    wasSta = true;
    inet = -1;
    probedAt = 0;
  }
  if (task) return;
  if (!probedAt || now - probedAt > (inet == 1 ? PROBE_OK_MS : PROBE_FAIL_MS)) {
    probedAt = now ? now : 1;
    if (xTaskCreate(probe, "inet", 4096, nullptr, 1, &task) != pdPASS) task = nullptr;
  }
}

void checkNow() {
  std::lock_guard<std::mutex> g(lock);
  requested = MODE_CHECK;
  requestedAt = millis();
}

bool install() {
  std::lock_guard<std::mutex> g(lock);
  if (latest.isEmpty() || compareVersions(latest.c_str(), FW_VERSION) <= 0) return false;
  requested = MODE_INSTALL;
  requestedAt = millis();
  return true;
}

void json(JsonObject o) {
  std::lock_guard<std::mutex> g(lock);
  if (inet >= 0) o["inet"] = inet == 1;
  if (checked) {
    o["latest"] = latest;
    o["newer"] = compareVersions(latest.c_str(), FW_VERSION) > 0;
    o["checked"] = (millis() - checkedAt) / 1000;
  }
  o["st"] = requested == MODE_INSTALL ? "installing" : requested == MODE_CHECK ? "checking" : "idle";
  if (error.length()) o["err"] = error;
  o["repo"] = GH_REPO;
  o["board"] = BOARD_ID;
}

}  // namespace netupd
