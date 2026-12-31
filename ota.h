#pragma once
#include <stdint.h>

// WiFi updates. The board asks a web page we publish whether there is a newer
// version, and only when the player taps for it. Everything here runs in steps
// from otaTick() on the main loop, so the screen keeps drawing.
enum OtaState : uint8_t {
  OTA_IDLE = 0,
  OTA_SCAN,       // listing networks, before the phone page can offer them
  OTA_PORTAL,     // our own hotspot is up, waiting for the phone
  OTA_CONNECT,
  OTA_CHECK,
  OTA_CURRENT,    // checked: nothing newer
  OTA_READY,      // checked: otaNewVersion() can be installed
  OTA_DOWNLOAD,
  OTA_DONE,       // installed; the sketch saves and restarts
  OTA_FAIL,       // see otaError()
};
enum OtaError : uint8_t { OTA_E_NONE = 0, OTA_E_WIFI, OTA_E_NET, OTA_E_BAD };

OtaState otaState();
OtaError otaError();
bool otaBusy();                // doing something: keep the screen awake
bool otaHasWifi();
const char *otaSsid();         // the saved home network
const char *otaApName();       // the hotspot, while OTA_PORTAL
const char *otaApPass();
const char *otaNewVersion();
uint8_t otaProgress();         // 0-100 while OTA_DOWNLOAD

void otaBegin(const char *version);   // once, from setup()
void otaSetup();               // start the hotspot
void otaCheck();               // connect and look
void otaInstall();             // only from OTA_READY
void otaTick(uint32_t now);
void otaStop();                // abandon whatever is going on, radio off
void otaForget();              // drop the saved network

// A freshly installed version is on trial until this is called: if it crashes or
// is reset first, the bootloader goes back to the previous one by itself.
void otaConfirmHealthy();
