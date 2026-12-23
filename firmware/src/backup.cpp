#include "backup.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

namespace backup {

namespace {
// So many hex digits, with : - or spaces between them as people write them
bool hexDigits(const char* s, size_t want) {
  if (!s) return false;
  size_t n = 0;
  for (; *s; s++) {
    if (*s == ':' || *s == '-' || *s == ' ') continue;
    if (!isxdigit((unsigned char)*s)) return false;
    n++;
  }
  return n == want;
}
}  // namespace

Summary check(const char* json, size_t n) {
  Summary s;
  if (!json || !n || n > MAX_SIZE) {
    s.err = "The backup file is empty or too big";
    return s;
  }
  JsonDocument doc;
  if (deserializeJson(doc, json, n)) {
    s.err = "The backup file is damaged";
    return s;
  }
  const char* app = doc["app"] | "";
  if (strcmp(app, APP) != 0) {
    s.err = "This is not a backup from the display";
    return s;
  }
  if ((doc["v"] | 0) > VERSION) {
    s.err = "The backup is from a newer version. Update the display first.";
    return s;
  }
  JsonArrayConst a = doc["devices"].as<JsonArrayConst>();
  if (a.isNull() || !doc["settings"].is<JsonObjectConst>()) {
    s.err = "The backup file is damaged";
    return s;
  }
  for (JsonObjectConst o : a) {
    if (!hexDigits(o["m"] | "", 12) || !hexDigits(o["k"] | "", 32)) {
      s.err = "The backup file is damaged";
      return s;
    }
    s.devices++;
  }
  if (!s.devices) {
    s.err = "The backup has no devices";
    return s;
  }
  s.saved = doc["saved"] | 0u;
  snprintf(s.id, sizeof(s.id), "%s", (const char*)(doc["id"] | ""));
  snprintf(s.fw, sizeof(s.fw), "%s", (const char*)(doc["fw"] | ""));
  s.ok = true;
  return s;
}

std::string body(JsonVariantConst doc) {
  std::string d, st;  // each on its own: serializeJson() writes a string over, it does not add to it
  serializeJson(doc["devices"], d);
  serializeJson(doc["settings"], st);
  return d + "|" + st;
}

}  // namespace backup
