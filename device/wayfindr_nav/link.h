// Phone link: BLE GATT server (same service as wayfindr_ble.ino) that receives the trip and starts it.
// Messages are JSON text, one per write. The trip message the phone sends (all strings):
//   {"disability_code":"deaf","destination_code":"gate2"}
// Optional "checkpoints":["Drop Bagasi","Check-in",...] (names in order) is proposed, not yet agreed with the team.
// Without it, the destination is the only checkpoint. Every name must be on the map (nav.h NAV_POINTS), or the
// trip is ignored; nav.h walks it with real positioning.
// Define LINK_NO_BLE to build only the message handling (PC tests).
#pragma once
#include <ArduinoJson.h>
#include "sim.h"
#include "nav.h"

const int LINK_MAX_CP = 20, LINK_NAME_LEN = 32, LINK_MSG_LEN = 512;  // 20 keeps progress-bar pills >= 11 px wide

static char linkNames[LINK_MAX_CP][LINK_NAME_LEN];  // the trip's names live here: app.h keeps only pointers
static const char *linkNamePtrs[LINK_MAX_CP];

static void linkCopyName(int i, const char *name) {
  strncpy(linkNames[i], name, LINK_NAME_LEN - 1);  // shortcut: cuts by bytes, can split a UTF-8 letter; fine for ASCII names
  linkNames[i][LINK_NAME_LEN - 1] = 0;
  linkNamePtrs[i] = linkNames[i];
}

// Handles one message from the phone. Returns true if it started a trip. Must run on the loop() task.
bool linkHandle(App &a, const char *raw, uint32_t now) {
  APP_LOG("From phone: %s\n", raw);
  JsonDocument msg;
  DeserializationError err = deserializeJson(msg, raw);
  if (err) { APP_LOG("link: bad JSON: %s\n", err.c_str()); return false; }
  if (!msg["disability_code"].is<const char *>() || !msg["destination_code"].is<const char *>()) {
    APP_LOG("link: ignored, expected disability_code and destination_code as strings\n");
    return false;
  }
  JsonVariantConst cps = msg["checkpoints"];
  const char *in[LINK_MAX_CP];  // check everything before touching linkNames: the current trip still points at them
  int n = 1;
  if (!cps.isNull()) {
    if (!cps.is<JsonArrayConst>() || cps.size() == 0 || cps.size() > (size_t)LINK_MAX_CP) {
      APP_LOG("link: ignored, checkpoints must be a list of 1 to %d names\n", LINK_MAX_CP);
      return false;
    }
    for (JsonVariantConst v : cps.as<JsonArrayConst>())
      if (!v.is<const char *>() || !*v.as<const char *>()) { APP_LOG("link: ignored, every checkpoint must be a non-empty string\n"); return false; }
    n = cps.size();
    for (int i = 0; i < n; i++) in[i] = cps[i].as<const char *>();
  } else {
    in[0] = msg["destination_code"].as<const char *>();
    if (!*in[0]) { APP_LOG("link: ignored, empty destination_code\n"); return false; }
  }
  for (int i = 0; i < n; i++)
    if (navFind(in[i]) < 0) { APP_LOG("link: ignored, \"%s\" is not on the map (nav.h NAV_POINTS)\n", in[i]); return false; }
  for (int i = 0; i < n; i++) linkCopyName(i, in[i]);
  APP_LOG("link: trip, disability %s, destination %s, %d checkpoint(s)\n", msg["disability_code"].as<const char *>(),
          msg["destination_code"].as<const char *>(), n);
  simRelease();  // a running demo trip ('r') stops walking itself
  return navTrip(a, linkNamePtrs, n, now);
}

#ifndef LINK_NO_BLE
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLE2902.h>

// Nordic UART UUIDs, as in wayfindr_ble.ino: nRF Connect recognises them
#define LINK_SVC_UUID "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
#define LINK_RX_UUID  "6e400002-b5a3-f393-e0a9-e50e24dcca9e"  // phone -> device
#define LINK_TX_UUID  "6e400003-b5a3-f393-e0a9-e50e24dcca9e"  // device -> phone (unused until the device reports back)

static QueueHandle_t linkQueue;  // BLE callbacks run on the BLE task; App is only touched from loop()

class LinkServerCB : public BLEServerCallbacks {
  void onConnect(BLEServer *) override { APP_LOG("link: phone connected\n"); }
  void onDisconnect(BLEServer *s) override { APP_LOG("link: phone disconnected\n"); s->startAdvertising(); }
};

class LinkRxCB : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *c) override {
    auto raw = c->getValue();
    if (raw.length() >= (size_t)LINK_MSG_LEN) { APP_LOG("link: ignored, message longer than %d bytes\n", LINK_MSG_LEN - 1); return; }
    char buf[LINK_MSG_LEN] = {};
    memcpy(buf, raw.c_str(), raw.length());
    if (xQueueSend(linkQueue, buf, 0) != pdTRUE) APP_LOG("link: busy, message dropped\n");
  }
};

void linkBegin() {
  linkQueue = xQueueCreate(2, LINK_MSG_LEN);
  BLEDevice::init("Wayfindr");
  BLEDevice::setMTU(517);  // allow ~500-byte messages instead of 20
  BLEServer *server = BLEDevice::createServer();
  server->setCallbacks(new LinkServerCB());
  BLEService *svc = server->createService(LINK_SVC_UUID);
  BLECharacteristic *tx = svc->createCharacteristic(LINK_TX_UUID, BLECharacteristic::PROPERTY_NOTIFY);
  tx->addDescriptor(new BLE2902());
  BLECharacteristic *rx = svc->createCharacteristic(LINK_RX_UUID, BLECharacteristic::PROPERTY_WRITE);
  rx->setCallbacks(new LinkRxCB());
  svc->start();
  BLEDevice::getAdvertising()->addServiceUUID(LINK_SVC_UUID);
  BLEDevice::startAdvertising();
  APP_LOG("link: advertising as Wayfindr\n");
}

// Call from loop(): handles messages the phone sent since the last call.
void linkPoll(App &a, uint32_t now) {
  char buf[LINK_MSG_LEN];
  while (xQueueReceive(linkQueue, buf, 0) == pdTRUE) linkHandle(a, buf, now);
}
#endif
