// Stand-ins for the ESP32 pieces ota.cpp uses, with the real signatures (core
// 3.3.11 / IDF 5.5) and enough behaviour to fail on purpose. ota_test.cpp only.
#pragma once
#include "../Arduino.h"
#include <functional>
#include <map>
#include <string>
#include <vector>
struct FakeWorld {
  // wifi
  std::vector<std::string> nets; int scan = -1; int status = 6; int mode = 0;
  std::string goodSsid, goodPass, trySsid, tryPass, apName, apPass; bool ap = false;
  // web: url -> body; status override; drop after n bytes; TLS refused
  std::map<std::string, std::string> web; int http = 200; long dropAt = -1; bool tlsBad = false;
  bool bundleUsed = false; int openClients = 0;
  // flash
  std::string flash; bool imageOk = true, bootSet = false, otaOpen = false, valid = false;
  int imgState = 1; long partSize = 0x300000;
};
extern FakeWorld W;
