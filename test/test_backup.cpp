// The backup file: what is accepted, what is not, and when two backups hold the same
#include <stdio.h>
#include <string.h>

#include <string>

#include "backup.h"

static int passed = 0, failed = 0;
#define CHECK(c)                                                    \
  do {                                                              \
    if (c) passed++;                                                \
    else failed++, printf("FAILED line %d: %s\n", __LINE__, #c);    \
  } while (0)

static const char* GOOD =
    R"({"app":"victron-display","v":1,"fw":"1.2.0","id":"a0b1c2d3e4f5","saved":1798024000,
        "devices":[{"m":"c0:2a:41:7e:19:d3","k":"00112233445566778899aabbccddeeff","n":"SmartShunt","t":2,"i":0},
                   {"m":"d45a11223344","k":"ffeeddccbbaa99887766554433221100","n":"Orion XS 1","t":15,"i":1}],
        "settings":{"lang":1,"bright":70,"night":false,"ssid":"Marina","pass":"segla2024"}})";

int main() {
  backup::Summary s = backup::check(GOOD, strlen(GOOD));
  CHECK(s.ok && s.devices == 2 && s.saved == 1798024000u && !strcmp(s.id, "a0b1c2d3e4f5") && !strcmp(s.fw, "1.2.0"));

  auto bad = [](const char* j) { return backup::check(j, strlen(j)); };
  CHECK(!bad("").ok);
  CHECK(!strcmp(bad("{not json").err, "The backup file is damaged"));
  CHECK(!strcmp(bad(R"({"app":"other","v":1,"devices":[],"settings":{}})").err, "This is not a backup from the display"));
  CHECK(!strcmp(bad(R"({"app":"victron-display","v":2,"devices":[],"settings":{}})").err,
                "The backup is from a newer version. Update the display first."));
  CHECK(!strcmp(bad(R"({"app":"victron-display","v":1,"devices":[],"settings":{}})").err, "The backup has no devices"));
  // a key one digit short, a MAC with a letter that is not hex, no settings
  CHECK(!bad(R"({"app":"victron-display","v":1,"devices":[{"m":"c02a417e19d3","k":"0011223344556677889aabbccddeeff"}],"settings":{}})").ok);
  CHECK(!bad(R"({"app":"victron-display","v":1,"devices":[{"m":"c02a417e19dx","k":"00112233445566778899aabbccddeeff"}],"settings":{}})").ok);
  CHECK(!bad(R"({"app":"victron-display","v":1,"devices":[{"m":"c02a417e19d3","k":"00112233445566778899aabbccddeeff"}]})").ok);
  // an old backup without a time or an id is still good
  backup::Summary o = bad(R"({"app":"victron-display","v":1,"devices":[{"m":"c02a417e19d3","k":"00112233445566778899aabbccddeeff"}],"settings":{}})");
  CHECK(o.ok && o.devices == 1 && o.saved == 0 && !*o.id);

  // the same devices and settings at another time, from another display: the same body
  JsonDocument a, b, c;
  deserializeJson(a, GOOD);
  deserializeJson(b, GOOD);
  b["saved"] = 1;
  b["id"] = "ffffffffffff";
  b["fw"] = "1.3.0";
  CHECK(backup::body(a) == backup::body(b));
  deserializeJson(c, GOOD);
  c["settings"]["lang"] = 2;
  CHECK(backup::body(a) != backup::body(c));
  deserializeJson(c, GOOD);
  c["devices"][1]["n"] = "Orion XS 2";
  CHECK(backup::body(a) != backup::body(c));

  printf("backup: %d passed, %d failed\n", passed, failed);
  return failed ? 1 : 0;
}
