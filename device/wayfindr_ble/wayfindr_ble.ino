// Wayfindr BLE starter: ESP32 GATT server the web app connects to via Web Bluetooth.
// Messages are JSON text, one message per write/notify. All values are strings (team protocol):
//   web -> device (destination): {"session_id":"","disability_code":"","destination_code":""}
//   device -> web (navigation):  {"next_checkpoint_code":"","distance":"","direction":"","is_correct":""}
//     distance in metres ("0" = arrived at that checkpoint), direction: left|right|straight|turn,
//     is_correct: "1" on the right route, "0" wrong.
// Needs the ArduinoJson library (v7). Open Serial Monitor at 115200.
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLE2902.h>
#include <ArduinoJson.h>

// Nordic UART UUIDs: apps like nRF Connect recognise them, which helps debugging
#define SVC_UUID "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
#define RX_UUID  "6e400002-b5a3-f393-e0a9-e50e24dcca9e" // phone -> ESP32
#define TX_UUID  "6e400003-b5a3-f393-e0a9-e50e24dcca9e" // ESP32 -> phone

BLEServer *server;
BLECharacteristic *tx;
bool connected = false;

// Current trip, set by the destination message from the web app
String sessionId, disabilityCode, destinationCode;

void sendJson(const JsonDocument &doc) {
  if (!connected) return;
  String out;
  serializeJson(doc, out);
  // A notification is cut to (MTU - 3) bytes; MTU is what the phone agreed to on connect
  uint16_t maxLen = server->getPeerMTU(server->getConnId()) - 3;
  if (out.length() > maxLen) Serial.printf("WARNING: %u-byte message, phone only accepts %u\n", out.length(), maxLen);
  tx->setValue(out);
  tx->notify();
  Serial.println("To phone: " + out);
}

void sendNavigation(const char *checkpoint, int distanceM, const char *direction, bool isCorrect) {
  JsonDocument msg;
  msg["next_checkpoint_code"] = checkpoint;
  msg["distance"] = String(distanceM);
  msg["direction"] = direction;
  msg["is_correct"] = isCorrect ? "1" : "0";
  sendJson(msg);
}

void handleMessage(const JsonDocument &msg) {
  if (!msg["session_id"].is<const char*>() || !msg["disability_code"].is<const char*>() ||
      !msg["destination_code"].is<const char*>()) {
    Serial.println("Ignored: expected session_id, disability_code and destination_code as strings");
    return;
  }
  sessionId = msg["session_id"].as<const char*>();
  disabilityCode = msg["disability_code"].as<const char*>();
  destinationCode = msg["destination_code"].as<const char*>();
  Serial.printf("Trip set: session %s, disability %s, destination %s\n",
                sessionId.c_str(), disabilityCode.c_str(), destinationCode.c_str());
}

class ServerCB : public BLEServerCallbacks {
  void onConnect(BLEServer*) override { connected = true; }
  void onDisconnect(BLEServer* s) override { connected = false; s->startAdvertising(); }
};

class RxCB : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override {
    String raw = c->getValue();
    Serial.println("From phone: " + raw);
    JsonDocument msg;
    DeserializationError err = deserializeJson(msg, raw);
    if (err) {
      Serial.printf("Bad JSON: %s\n", err.c_str());
      return;
    }
    handleMessage(msg);
  }
};

void setup() {
  Serial.begin(115200);
  pinMode(0, INPUT_PULLUP);                 // BOOT button sends a test navigation message
  BLEDevice::init("Wayfindr");
  BLEDevice::setMTU(517);                   // allow ~500-byte messages instead of 20
  server = BLEDevice::createServer();
  server->setCallbacks(new ServerCB());
  BLEService *svc = server->createService(SVC_UUID);
  tx = svc->createCharacteristic(TX_UUID, BLECharacteristic::PROPERTY_NOTIFY);
  tx->addDescriptor(new BLE2902());
  BLECharacteristic *rx = svc->createCharacteristic(RX_UUID, BLECharacteristic::PROPERTY_WRITE);
  rx->setCallbacks(new RxCB());
  svc->start();
  BLEDevice::getAdvertising()->addServiceUUID(SVC_UUID);
  BLEDevice::startAdvertising();
  Serial.println("Advertising as Wayfindr");
}

void loop() {
  // Test only: each BOOT press walks 30 -> 20 -> 10 -> 0 m (arrived) towards CP-01, then repeats.
  // Real navigation data replaces this once positioning exists.
  static int testDistance = 30;
  if (connected && digitalRead(0) == LOW) {
    sendNavigation("CP-01", testDistance, "straight", true);
    testDistance = testDistance > 0 ? testDistance - 10 : 30;
    delay(300);                             // shortcut: crude debounce, replace with real button handling later
  }
}
