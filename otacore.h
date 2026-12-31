#pragma once
// The parts of the WiFi updater that are plain logic: no radio, no flash, so the
// tests run exactly what the board runs.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <string>

struct OtaInfo {
  char version[16] = "";
  char file[40] = "";
  uint32_t size = 0;
  char sha256[65] = "";
};

// "3.12.0" against "3.9": numeric per part, missing parts are 0.
static inline int otaVersionCmp(const char *a, const char *b) {
  while (*a || *b) {
    long x = strtol(a, (char **)&a, 10), y = strtol(b, (char **)&b, 10);
    if (x != y) return x < y ? -1 : 1;
    if (*a == '.') a++; else if (*a) return 0;   // not a version: never "newer"
    if (*b == '.') b++; else if (*b) return 0;
  }
  return 0;
}

// One string or number out of a flat JSON object. latest.json is written by
// tools/stage_web.py and holds four of them; a whole parser would be a library.
static inline bool otaJsonField(const std::string &j, const char *key, char *out, size_t cap) {
  std::string k = std::string("\"") + key + "\"";
  size_t p = j.find(k);
  if (p == std::string::npos) return false;
  p = j.find_first_not_of(" \t\r\n", p + k.size());
  if (p == std::string::npos || j[p] != ':') return false;
  p = j.find_first_not_of(" \t\r\n", p + 1);
  if (p == std::string::npos) return false;
  size_t e;
  if (j[p] == '"') e = j.find('"', ++p);
  else e = j.find_first_of(",} \t\r\n", p);
  if (e == std::string::npos || e == p || e - p >= cap) return false;
  memcpy(out, j.data() + p, e - p);
  out[e - p] = 0;
  return true;
}

// Refuses anything malformed rather than guessing: every field is needed, and
// the file is a bare name so it can only ever come from our own folder.
static inline bool otaParse(const std::string &j, OtaInfo *o) {
  char n[12];
  if (!otaJsonField(j, "version", o->version, sizeof(o->version)) ||
      !otaJsonField(j, "file", o->file, sizeof(o->file)) ||
      !otaJsonField(j, "sha256", o->sha256, sizeof(o->sha256)) ||
      !otaJsonField(j, "size", n, sizeof(n))) return false;
  if (strspn(o->version, "0123456789.") != strlen(o->version)) return false;
  if (o->file[0] == '.' ||
      strspn(o->file, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") !=
          strlen(o->file)) return false;
  if (strlen(o->sha256) != 64 || strspn(o->sha256, "0123456789abcdef") != 64) return false;
  if (strspn(n, "0123456789") != strlen(n)) return false;
  o->size = (uint32_t)strtoul(n, nullptr, 10);
  return o->size > 0;
}

// Network names are chosen by strangers and end up in a page.
static inline std::string otaHtmlEscape(const std::string &s) {
  std::string o;
  for (char c : s) switch (c) {
    case '&': o += "&amp;"; break;
    case '<': o += "&lt;"; break;
    case '>': o += "&gt;"; break;
    case '"': o += "&quot;"; break;
    case '\'': o += "&#39;"; break;
    default: o += c;
  }
  return o;
}
