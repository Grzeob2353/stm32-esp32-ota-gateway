# STM32 + ESP32 Dual-MCU IoT Gateway

Firmware for a dual-MCU gateway combining an **STM32F401CCU6** (bare-metal C) real-time node with an **ESP32-WROOM-32D** (ESP-IDF / FreeRTOS) Wi-Fi bridge. Supports remote STM32 firmware updates over Wi-Fi via ST's built-in UART ROM bootloader (AN3155 / AN2606).

## Architecture

```text
  [ Browser / curl ]
         |  Wi-Fi (SoftAP 192.168.4.1, DNS :53)
         |  HTTP :80 + WebSocket /ws + POST /ota
         v
  +----------------------------------------------------------+
  | ESP32-WROOM-32D (ESP-IDF + FreeRTOS)                     |
  |   Core 0: Wi-Fi AP/STA, Captive DNS, HTTP/WS, AN3155 OTA |
  |   Core 1: stm32_worker task + FreeRTOS command queue     |
  +---------+-----------------------------------+------------+
            | UART2 (115200 8N1 / 8E1 OTA)      | GPIO19 (open-drain)
            v                                   v
  +----------------------------------------------------------+
  | STM32F401CCU6 Black Pill (84 MHz, Bare-Metal C, IWDG)    |
  |   - RFID RC522 (SPI1)       - HC-SR04 (TIM4 Capture)     |
  |   - KY-037 + SN74LS14NC     - Relay, RGB, Buzzer (PWM)   |
  +----------------------------------------------------------+
```

### Implementation Details
- **Binary UART Protocol (`common/`):** `[0xAA 0x55][CMD][LEN][PAYLOAD][CRC16-CCITT]` with byte-by-byte parser, `ACK`/`NACK`, retries, and host unit tests (`ctest`).
- **STM32 UART Bootloader OTA (`AN3155`):**
  1. ESP32 locks `UART2` and sends `PROTO_CMD_ENTER_BOOTLOADER`.
  2. STM32 writes a boot token into `.noinit` SRAM and triggers `SCB->AIRCR` system reset so `IWDG` is disabled; `SystemInit()` remaps System Memory and jumps to `0x1FFF0000` before `PLL` or `IWDG` initialization.
  3. ESP32 switches `UART2` to `115200 8E1`, syncs with `0x7F`, checks chip PID (`0x0433`), runs `Extended Erase (0x44)` for required sectors, streams `Write Memory (0x31)` in 256-byte pages, verifies `CRC32` via `Read Memory (0x11)`, restores `8N1`, and toggles `NRST`.
- **STM32 Firmware (`stm32/`):** Custom startup assembly, linker script (`.noinit`), 84 MHz PLL clock setup with HSI fallback, interrupt-driven `USART1`, `TIM4` 1 us input capture (`HC-SR04`), `SPI1` `MFRC522` driver, `TIM1_CH1` 2 kHz PWM buzzer, GPIO sensors/actuators, and 2 s `IWDG`.
- **ESP32 Firmware (`esp32/`):** `Core 0` handles Wi-Fi SoftAP/STA, Captive Portal UDP DNS (`:53`), HTTP/WebSocket server (`:80`), and AN3155 OTA; `Core 1` runs `stm32_worker` polling telemetry every `250 ms` and draining a FreeRTOS command queue.

## Repository Structure

- `common/` - Shared C11 protocol encoder/decoder, CRC16-CCITT, and host unit tests (`test_proto.c`).
- `stm32/` - Bare-metal STM32F401CCU6 CMake project (`arm-none-eabi-gcc`), drivers, linker script, and vector table.
- `esp32/` - ESP-IDF project (`uart_link`, `stm32_ota`, `stm32_worker`, `dns_server`, `wifi_ota_server`).

## Wiring

### ESP32 <-> Black Pill (3.3 V)
| ESP32-WROOM-32D | Black Pill (`STM32F401CCU6`) | Function |
| :--- | :--- | :--- |
| `GND` | `G` (`GND`) | Common ground |
| `D17` (`UART2_TX`) | `A10` (`USART1_RX`) | App protocol + AN3155 bootloader |
| `D16` (`UART2_RX`) | `A9` (`USART1_TX`) | App protocol + AN3155 bootloader |
| `D19` (open-drain) | `R` (`NRST`) | Hardware reset (`LOW` 50 ms) |

### STM32 Peripherals
| Peripheral | Module Pin | Black Pill Pin | Notes |
| :--- | :--- | :--- | :--- |
| RFID RC522 (3.3 V only) | `SDA / SCK / MISO / MOSI / RST` | `A4 / A5 / A6 / A7 / B0` | `SPI1` @ 1.31 MHz, power `3.3` / `G` |
| HC-SR04 (5 V) | `TRIG` / `ECHO` | `B7` / `B6` | `B6` is 5V-tolerant (`FT`); disconnect `B6` before AN3155 boot (AN2606 `I2C1` probe) |
| KY-037 / SN74LS14NC | `DO` / inverter out | `B8` / `B9` | 5V-tolerant (`FT`) inputs |
| Relay / RGB / Buzzer | `IN` / `R, G, B` / `+` | `B12` / `B13, B14, B15` / `A8` | Passive buzzer driven by 2 kHz PWM (`TIM1_CH1`) |

## HTTP & WebSocket API (Port 80)

- `GET /` - Dashboard (`ws://` with HTTP polling fallback + `.bin` OTA upload)
- `GET /ws` - WebSocket stream (250 ms telemetry; accepts `{"cmd":"led"}` and `{"cmd":"actuators","mask":N}`)
- `GET /api/status`, `GET /api/telemetry` - Current snapshot from Core 1 worker
- `POST /api/led`, `POST /api/actuators?mask=N` - Enqueue actuator commands to Core 1
- `POST /ota` - Stream `.bin` firmware to STM32 via AN3155 + CRC32 verification

## Build, Test & Flash

### Host Protocol Tests
```bash
cmake -S common -B common/build -G Ninja
cmake --build common/build
ctest --test-dir common/build --output-on-failure
```

### STM32F401CCU6
```bash
cmake -S stm32 -B stm32/build -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake
cmake --build stm32/build
```
Initial flash over USB DFU (`BOOT0` + `NRST`):
```bash
dfu-util -d 0483:df11 -a 0 -s 0x08000000:leave -D stm32/build/stm32_gateway_fw.bin
```
Remote Wi-Fi OTA update:
```bash
curl -X POST --data-binary @stm32/build/stm32_gateway_fw.bin http://192.168.4.1/ota
```

### ESP32 (ESP-IDF)
```bash
source /opt/esp-idf/export.sh
cd esp32
idf.py set-target esp32
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```
Run `idf.py menuconfig` (`STM32 OTA Gateway Configuration`) to set Wi-Fi STA credentials instead of the default `STM32-OTA-Gateway` SoftAP.
