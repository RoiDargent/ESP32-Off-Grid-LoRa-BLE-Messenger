#include <Arduino.h>
#include <NimBLEDevice.h>
#include <SPI.h>
#include <LoRa.h>

// BLE UUID 
#define SERVICE_UUID  "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define CHAR_TX_UUID  "beb5483e-36e1-4688-b7f5-ea07361b26a8" // Notify
#define CHAR_RX_UUID  "820bdae5-22d7-4632-a0ce-a12882a46613" // Write

// LoRa
#define LORA_SCK   18
#define LORA_MISO  19
#define LORA_MOSI  23
#define LORA_SS     5
#define LORA_RST   14
#define LORA_DIO0   2
#define LORA_FREQ  433E6

// FreeRTOS Queues
QueueHandle_t bleToLoraQueue;
QueueHandle_t loraToBleQueue;

NimBLECharacteristic* pTxCharacteristic = nullptr;
volatile bool deviceConnected = false;

void bleTask(void *pvParameters);
void loraTask(void *pvParameters);

class MyServerCallbacks : public NimBLEServerCallbacks {
#if defined(NIMBLE_CPP_VERSION_MAJOR) && (NIMBLE_CPP_VERSION_MAJOR >= 2)
  void onConnect(NimBLEServer* s, NimBLEConnInfo& connInfo) override {
    deviceConnected = true;
    Serial.println("[BLE] Phone connected.");
  }
  void onDisconnect(NimBLEServer* s, NimBLEConnInfo& connInfo, int reason) override {
    deviceConnected = false;
    Serial.println("[BLE] Connection lost, restarting advertising...");
    NimBLEDevice::startAdvertising();
  }
#else
  void onConnect(NimBLEServer* s) override {
    deviceConnected = true;
    Serial.println("[BLE] Phone connected.");
  }
  void onDisconnect(NimBLEServer* s) override {
    deviceConnected = false;
    Serial.println("[BLE] Connection lost, restarting advertising...");
    NimBLEDevice::startAdvertising();
  }
#endif
};

class MyCharacteristicCallbacks : public NimBLECharacteristicCallbacks {
#if defined(NIMBLE_CPP_VERSION_MAJOR) && (NIMBLE_CPP_VERSION_MAJOR >= 2)
  void onWrite(NimBLECharacteristic* pCharacteristic, NimBLEConnInfo& connInfo) override {
#else
  void onWrite(NimBLECharacteristic* pCharacteristic) override {
#endif
    std::string rxValue = pCharacteristic->getValue();
    if (rxValue.length() > 0) {
      char msgFromPhone[32];
      snprintf(msgFromPhone, sizeof(msgFromPhone), "%.31s", rxValue.c_str());

      Serial.print("[BLE RX] : ");
      Serial.println(msgFromPhone);

      if (xQueueSend(bleToLoraQueue, msgFromPhone, pdMS_TO_TICKS(10)) != pdPASS) {
        Serial.println("[WARNING] bleToLoraQueue is full, message couldn't be sent!");
      }
    }
  }
};

void setup() {
  Serial.begin(115200);

  bleToLoraQueue = xQueueCreate(10, sizeof(char[32]));
  loraToBleQueue = xQueueCreate(10, sizeof(char[32]));

  // Core 0: BLE Task
  xTaskCreatePinnedToCore(
    bleTask,
    "BLE_Task",
    4096,
    NULL,
    1,
    NULL,
    0
  );

  // Core 1: LoRa Task
  xTaskCreatePinnedToCore(
    loraTask,
    "LoRa_Task",
    4096,
    NULL,
    1,
    NULL,
    1
  );
}

void loop() {
  vTaskDelete(NULL);
}

void bleTask(void *pvParameters) {
  Serial.println("[BLE] Task started on Core 0.");

  NimBLEDevice::init("ESP32_LoRa_Node");
  NimBLEServer* pServer = NimBLEDevice::createServer();
  pServer->setCallbacks(new MyServerCallbacks());

  NimBLEService* pService = pServer->createService(SERVICE_UUID);

  pTxCharacteristic = pService->createCharacteristic(
    CHAR_TX_UUID,
    NIMBLE_PROPERTY::NOTIFY
  );

  NimBLECharacteristic* pRxCharacteristic = pService->createCharacteristic(
    CHAR_RX_UUID,
    NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR
  );
  pRxCharacteristic->setCallbacks(new MyCharacteristicCallbacks());

  pService->start();
  pServer->start();

  NimBLEAdvertising* pAdvertising = NimBLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID);
  pAdvertising->setName("ESP32_LoRa_Node");
#if defined(NIMBLE_CPP_VERSION_MAJOR) && (NIMBLE_CPP_VERSION_MAJOR >= 2)
  pAdvertising->enableScanResponse(true);
#else
  pAdvertising->setScanResponse(true);
#endif
  pAdvertising->start();

  Serial.println("[BLE] Advertising started, waiting for connection...");

  char msgFromLora[32];

  for (;;) {
    if (xQueueReceive(loraToBleQueue, &msgFromLora, portMAX_DELAY) == pdPASS) {
      if (deviceConnected) {
        pTxCharacteristic->setValue((uint8_t*)msgFromLora, strlen(msgFromLora));
        pTxCharacteristic->notify();

        Serial.print("[BLE TX] Sent to phone: ");
        Serial.println(msgFromLora);
      } else {
        Serial.print("[BLE TX] No phone connected, packet discarded: ");
        Serial.println(msgFromLora);
      }
    }
  }
}

void loraTask(void *pvParameters) {
  Serial.println("[LoRa] Task started on Core 1.");

  SPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_SS);
  LoRa.setPins(LORA_SS, LORA_RST, LORA_DIO0);

  while (!LoRa.begin(LORA_FREQ)) {
    Serial.println("[ERROR] LoRa couldn't start! Check pin connections...");
    vTaskDelay(pdMS_TO_TICKS(2000));
  }

  Serial.println("[LoRa] Module ready, RX and TX active.");

  char txMsg[32];
  char rxMsg[32];

  for (;;) {
    if (xQueueReceive(bleToLoraQueue, &txMsg, 0) == pdPASS) {
      LoRa.beginPacket();
      LoRa.print(txMsg);
      LoRa.endPacket();

      Serial.print("[LoRa TX] Broadcasted: ");
      Serial.println(txMsg);
    }

    int packetSize = LoRa.parsePacket();
    if (packetSize > 0) {
      int idx = 0;
      while (LoRa.available() && idx < (int)(sizeof(rxMsg) - 1)) {
        rxMsg[idx++] = (char)LoRa.read();
      }
      rxMsg[idx] = '\0';

      while (LoRa.available()) {
        LoRa.read();
      }

      Serial.print("[LoRa RX] Packet received (RSSI: ");
      Serial.print(LoRa.packetRssi());
      Serial.print(" dBm): ");
      Serial.println(rxMsg);

      if (xQueueSend(loraToBleQueue, rxMsg, pdMS_TO_TICKS(10)) != pdPASS) {
        Serial.println("[WARNING] loraToBleQueue is full, packet couldn't be transmitted to phone!");
      }
    }

    vTaskDelay(pdMS_TO_TICKS(10));
  }
}