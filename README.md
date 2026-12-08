# ESP32 Off-Grid LoRa & BLE Messenger Node

An off-grid communication bridge built on the **ESP32** that enables smartphones to exchange text messages without cellular coverage, Wi-Fi, or internet access. Each node acts as a personal wireless transceiver—connecting to a user's phone via **Bluetooth Low Energy (BLE)** and relaying messages over long-range **LoRa** radio frequencies to other nodes in the area.

---

## Overview

In remote areas, outdoor expeditions, or emergency scenarios where traditional telecommunications infrastructure is unavailable or overloaded, smartphones lose their ability to communicate. This firmware turns an ESP32 paired with an SX127x LoRa module into a pocket-sized gateway:

1. **Phone to Node (BLE):** A user writes a message on a mobile app and sends it to the ESP32 over BLE.
2. **Node to Air (LoRa):** The ESP32 queues the message and broadcasts it via LoRa radio.
3. **Air to Node (LoRa):** Nearby ESP32 nodes capture the incoming LoRa packet.
4. **Node to Phone (BLE):** The receiving node pushes the message to its connected smartphone via BLE notifications.

---

## Key Features

* **Dual-Core FreeRTOS Architecture:** Separates radio and Bluetooth workloads across both ESP32 cores to prevent blocking and packet loss.
* **Lightweight BLE Stack:** Uses **NimBLE** (`NimBLE-Arduino`) instead of the standard Bluedroid stack to drastically reduce RAM and flash footprint, with built-in compatibility for both NimBLE v1.x and v2.x.
* **Thread-Safe Inter-Core Messaging:** Uses FreeRTOS queues (`bleToLoraQueue` and `loraToBleQueue`) to safely pass payloads between cores without race conditions.
* **Automatic Reconnection:** Restarts BLE advertising automatically whenever a smartphone disconnects.
* **Watchdog-Safe Execution:** Non-blocking queue polling ensures continuous LoRa packet reception while maintaining FreeRTOS task watchdog stability.

---

## System Architecture

* **Core 0 (`BLE_Task`):** Initializes the `ESP32_LoRa_Node` peripheral, manages client connections, writes incoming smartphone messages into `bleToLoraQueue`, and forwards packets from `loraToBleQueue` to the phone via `NOTIFY`.
* **Core 1 (`LoRa_Task`):** Manages SPI communication with the LoRa transceiver, transmits queued outgoing messages, and continuously polls for incoming radio packets.
* **Queue Specifications:** Both FreeRTOS queues hold up to **10 messages**, with each payload capped at **31 characters** (32-byte null-terminated buffer).

---

## Hardware Requirements & Wiring

### Components
* **Microcontroller:** ESP32 Development Board (ESP32-WROOM-32 or similar)
* **LoRa Transceiver:** SX1278 (Ra-01 / Ra-02 for 433 MHz) or SX1276 (868/915 MHz)
* **Antenna:** Frequency-matched SMA/spring antenna (always connect the antenna before powering on the module)

### Pinout Configuration (VSPI)

| LoRa Pin | ESP32 GPIO | Function |
| :--- | :--- | :--- |
| **3.3V** | **3V3** | Power Supply *(Do NOT connect to 5V)* |
| **GND** | **GND** | Common Ground |
| **SCK** | **GPIO 18** | SPI Clock |
| **MISO** | **GPIO 19** | SPI Master In Slave Out |
| **MOSI** | **GPIO 23** | SPI Master Out Slave In |
| **NSS (CS)** | **GPIO 5** | SPI Chip Select |
| **RESET** | **GPIO 14** | Module Hardware Reset |
| **DIO0** | **GPIO 2** | Packet TX/RX Interrupt |

> **Frequency Note:** The default frequency in `main.cpp` is set to `433E6` (433 MHz). Update `#define LORA_FREQ` to `868E6` or `915E6` depending on your hardware and regional regulations.

---

## BLE GATT Profile

* **Device Name:** `ESP32_LoRa_Node`

| Type | UUID | Properties | Direction & Purpose |
| :--- | :--- | :--- | :--- |
| **Service** | `4fafc201-1fb5-459e-8fcc-c5c9c331914b` | Primary | Main LoRa Bridge Service |
| **TX Characteristic** | `beb5483e-36e1-4688-b7f5-ea07361b26a8` | `NOTIFY` | ESP32 → Phone (Incoming LoRa messages) |
| **RX Characteristic** | `820bdae5-22d7-4632-a0ce-a12882a46613` | `WRITE`, `WRITE_NR` | Phone → ESP32 (Outgoing LoRa messages) |

---

## Getting Started

### 1. PlatformIO Configuration
Add the required dependencies to your `platformio.ini` file:

```ini
[env:esp32dev]
platform = espressif32
board = esp32dev
framework = arduino
monitor_speed = 115200
lib_deps =
    h2zero/NimBLE-Arduino
    sandeepmistry/LoRa
```

### 2. Flash & Test
1. Wire the LoRa module to two separate ESP32 boards following the pinout table above.
2. Build and upload the firmware to both devices.
3. Open a BLE debugging app on two smartphones (such as **nRF Connect for Mobile** or a custom client) and connect each phone to its respective `ESP32_LoRa_Node`.
4. Enable notifications on the **TX Characteristic** (`beb5483e-...`) on both phones.
5. Write a UTF-8 text string (up to 31 bytes) to the **RX Characteristic** (`820bdae5-...`) on Phone A—it will be transmitted over LoRa and appear on Phone B.

---

## Roadmap

* [ ] Add node addressing (Sender ID / Target ID) to support multi-node networks
* [ ] Implement packet sequence numbers and ACK (acknowledgment) confirmation
* [ ] Enable hardware CRC verification and RSSI/SNR metadata forwarding to the mobile client
* [ ] Support larger payloads via packet fragmentation