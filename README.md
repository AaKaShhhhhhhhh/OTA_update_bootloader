<p align="center">
  <img src="https://img.shields.io/badge/Platform-ESP32-blue?style=for-the-badge&logo=espressif" alt="ESP32"/>
  <img src="https://img.shields.io/badge/ESP--IDF-v5.3.2-green?style=for-the-badge" alt="ESP-IDF"/>
  <img src="https://img.shields.io/badge/License-CC0--1.0-lightgrey?style=for-the-badge" alt="License"/>
</p>

<h1 align="center">⚡ ESP32 Custom Bootloader Override & OTA Firmware Demo</h1>

<p align="center">
  A hands-on ESP-IDF project that <b>replaces the second-stage bootloader</b> with a custom one
  and ships a Wi-Fi <b>OTA firmware update</b> demo built around a "Smart Coffee Machine".
</p>

---

## 📖 Table of Contents

- [Overview](#-overview)
- [What is a Bootloader (and why override it)?](#-what-is-a-bootloader)
- [High-Level Boot Flow](#-high-level-boot-flow)
- [Project Structure](#-project-structure)
- [The Custom Bootloader](#-the-custom-bootloader)
- [The Application: Smart Coffee Machine](#-the-application-smart-coffee-machine)
- [Partition Layout & OTA Slots](#-partition-layout--ota-slots)
- [Runtime Sequence Diagrams](#-runtime-sequence-diagrams)
- [Building & Flashing](#-building--flashing)
- [Development Container](#-development-container)
- [Testing](#-testing)
- [Configuration Cheat-Sheet](#-configuration-cheat-sheet)
- [How to Conditionally Override the Bootloader](#-conditionally-override-the-bootloader)

---

## 🧭 Overview

This repository demonstrates two powerful ESP-IDF techniques that are normally kept behind
the scenes:

1. **Second-stage bootloader override** — Instead of using Espressif's stock bootloader, we
   supply our own implementation (`bootloader_main()`) that still performs all the required
   hardware bring-up, but adds a branded banner and instrumentation.
2. **Over-the-Air (OTA) firmware updates** — The user application connects to Wi-Fi, downloads
   a new firmware image from a local HTTP server, writes it to the inactive OTA partition, and
   reboots into it — with a hardware "recovery" button to roll back.

The demo is wrapped in a playful **Smart Coffee Machine** narrative (V1 blinks slowly and
waits for an update; V2 blinks rapidly to show the upgrade landed).

---

## 🔧 What is a Bootloader?

On an ESP32, code does not start at your `app_main()`. The chip powers on and runs a small,
masked **ROM bootloader** baked into the silicon. That ROM code is responsible only for the
bare minimum, then it hands control to the **second-stage bootloader** flashed at
`0x1000`. The second-stage bootloader's real job is to:

1. Initialize clocks, caches, MMU and flash.
2. Read the partition table.
3. Decide which application partition is *active* (via `otadata`).
4. Map that partition into instruction memory and **jump** to it.

ESP-IDF normally builds this second-stage bootloader for you. By placing a component inside a
`bootloader_components/` directory, we take over that build step entirely.

---

## 🚀 High-Level Boot Flow

```mermaid
flowchart TD
    A[Power On / Reset] --> B[ROM Bootloader<br/>masked in silicon]
    B -->|jump to 0x1000| C[Custom Second-Stage Bootloader<br/>bootloader_main&#40;&#41;]
    C --> D[bootloader_init&#40;&#41;<br/>clocks, cache, MMU]
    D --> E[Load partition table]
    E --> F[Read otadata<br/>select active slot]
    F --> G[Map app partition<br/>into IROM & jump]
    G --> H[app_main&#40;&#41;<br/>Smart Coffee Machine]
    H --> I{FIRMWARE_VERSION?}
    I -->|1| J[Slow blink + OTA update task]
    I -->|2| K[Rapid blink]
    J --> L[Download coffee_v2.bin<br/>from HTTP server]
    L --> M[Write to ota_1 + set boot partition]
    M --> N[esp_restart&#40;&#41; &#8594; back to C]
```

---

## 📂 Project Structure

```
esp-bootloader/
├── .gitignore                      ← ignores build output, binaries, IDE files
├── .devcontainer/
│   └── devcontainer.json           ← reproducible ESP-IDF v5.3.2 Docker env
├── .vscode/                        ← editor C/C++ IntelliSense settings
└── custom_bootloader_override/     ← the ESP-IDF project
    ├── CMakeLists.txt              ← top-level project definition
    ├── sdkconfig                    ← generated ESP-IDF configuration
    ├── partitions.csv              ← OTA partition table
    ├── factory_bootloader.bin       ← recovered reference bootloader (git-ignored)
    ├── true_factory_bootloader.bin  ← recovered reference bootloader (git-ignored)
    ├── pytest_custom_bootloader_override.py  ← integration test
    ├── main/
    │   ├── CMakeLists.txt
    │   └── bootloader_override_example_main.c ← Smart Coffee Machine app
    └── bootloader_components/
        └── my_bootloader/          ← ★ overrides the second-stage bootloader
            ├── CMakeLists.txt      ← links bootloader .ld scripts
            ├── Kconfig.projbuild   ← optional welcome-message config (commented)
            └── bootloader_start.c  ← the custom bootloader entry point
```

---

## 🛡️ The Custom Bootloader

> File: `custom_bootloader_override/bootloader_components/my_bootloader/bootloader_start.c`

This is the heart of the override. The ROM bootloader calls `bootloader_main()` directly.
Our implementation re-uses Espressif's own helpers so we stay 100% compatible with the
normal boot process while injecting our own branding.

```mermaid
sequenceDiagram
    participant ROM as ROM Bootloader
    participant C as Custom bootloader_main()
    participant HAL as bootloader_init()
    participant PT as Partition Table
    participant OTA as otadata
    participant APP as Application

    ROM->>C: call bootloader_main()
    C->>HAL: bootloader_init()
    HAL-->>C: ESP_OK (clocks/cache/MMU ready)
    C->>PT: bootloader_utility_load_partition_table()
    PT-->>C: bootloader_state_t
    C->>OTA: bootloader_utility_get_selected_boot_partition()
    OTA-->>C: selected_slot
    C->>APP: bootloader_utility_load_boot_image()
    Note over APP: CPU jumps here, app_main() runs
```

Step by step (`bootloader_start.c`):

| # | Call | Purpose |
|---|------|---------|
| 1 | `bootloader_init()` | Bring up crystal clocks, flash cache and MMU. Bails out on failure. |
| 2 | `ESP_LOGI` banner | Prints the branded *"Welcome to Aakash's Secure Custom Bootloader!"* banner. |
| 3 | `bootloader_utility_load_partition_table()` | Parse `partitions.csv` from flash into `bootloader_state_t`. |
| 4 | `bootloader_utility_get_selected_boot_partition()` | Inspect `otadata` to find the active OTA slot. |
| 5 | `bootloader_utility_load_boot_image()` | Map the chosen app into IROM and jump to it. |

> ⚠️ **Important:** Functions invoked *during* the loading stage must live in
> `iram_loader_seg` so they are not overwritten while the image is being loaded. If you
> override such functions, supply a linker script that places them in the right section.
> Our component already links the native `bootloader.ld` / `bootloader.rom.ld` scripts
> (`bootloader_components/my_bootloader/CMakeLists.txt`).

---

## ☕ The Application: Smart Coffee Machine

> File: `custom_bootloader_override/main/bootloader_override_example_main.c`

The application simulates a coffee machine firmware that can update itself over Wi-Fi.

### Features

- **Wi-Fi STA connection** to a lab access point (`JioFiber-udCu5`).
- **HTTP OTA download** of `coffee_v2.bin` from a Debian server (`192.168.29.143:8080`).
- **Two firmware personalities** selected at compile time via `FIRMWARE_VERSION`:
  - `1` → Slow blink + spawns the OTA update task (the "waiting for update" state).
  - `2` → Rapid blink, no update task (the "upgraded" state, prevents re-downloading).
- **Hardware recovery button** on `GPIO4` (active-low). When held at boot, the device
  **rolls back** to the factory `ota_0` slot and reboots.
- **Status LED** on `GPIO2` (onboard blue LED).

### Build-time configuration block

```c
#define WIFI_SSID                      "JioFiber-udCu5"
#define WIFI_PASS                      "12345678"
#define SERVER_IP                      "192.168.29.143"
#define BLINK_GPIO                     2
#define EXTERNAL_RECOVERY_BUTTON_GPIO  4
#define FIRMWARE_VERSION               1   // set to 2 to build the update image
```

### Recovery-button flow

```mermaid
flowchart TD
    A[app_main&#40;&#41;] --> B{nvs_flash_init ok?}
    B -->|no| B1[erase + re-init]
    B -->|yes| C[init GPIOs]
    C --> D{GPIO4 held low?}
    D -->|yes| E[Find factory ota_0 partition]
    E --> F[esp_ota_set_boot_partition&#40;factory&#41;]
    F --> G[esp_restart&#40;&#41; &#8594; rollback]
    D -->|no| H{FIRMWARE_VERSION}
    H -->|1| I[Slow blink + OTA task]
    H -->|2| J[Rapid blink]
```

---

## 🗂️ Partition Layout & OTA Slots

> File: `custom_bootloader_override/partitions.csv`

```
# Name,   Type, SubType, Offset,  Size,   Flags
nvs,      data, nvs,     0xa000,  0x3000,
otadata,  data, ota,     ,        0x2000,
ota_0,    app,  ota_0,   0x10000, 1920K,
ota_1,    app,  ota_1,   ,        1920K,
```

Visualized on flash:

```
0x0000  ┌─────────────────────────────┐
        │  ROM bootloader (silicon)   │  not on flash
0x1000  ├─────────────────────────────┤
        │  Custom 2nd-stage bootloader │  ← our override
0xa000  ├─────────────────────────────┤
        │  nvs (0x3000)                │  Wi-Fi creds / NVS
0xd000  ├─────────────────────────────┤
        │  otadata (0x2000)            │  active-slot bookkeeping
0x10000 ├─────────────────────────────┤
        │  ota_0  (1920K)  ▮ factory   │  Slot A (V1)
        ├─────────────────────────────┤
        │  ota_1  (1920K)  ▮ update    │  Slot B (V2, written by OTA)
        └─────────────────────────────┘
```

---

## 🔄 Runtime Sequence Diagrams

### Normal OTA update (V1 → V2)

```mermaid
sequenceDiagram
    participant Dev as Device (V1)
    participant Srv as Debian HTTP Server
    participant OTA as ota_1 partition

    Dev->>Dev: slow blink loop
    Dev->>Srv: GET http://192.168.29.143:8080/coffee_v2.bin
    Srv-->>Dev: 200 OK + stream bytes
    Dev->>OTA: esp_ota_begin / esp_ota_write (stream)
    Dev->>OTA: esp_ota_end
    Dev->>OTA: esp_ota_set_boot_partition(ota_1)
    Dev->>Dev: esp_restart()
    Note over Dev: reboot → custom bootloader picks ota_1
    Dev->>Dev: rapid blink (V2 confirmed)
```

### Emergency rollback (recovery button)

```mermaid
sequenceDiagram
    participant User as User (holds GPIO4)
    participant Dev as Device
    participant Fac as ota_0 partition

    User->>Dev: hold recovery button at power-on
    Dev->>Dev: gpio_get_level(GPIO4) == 0
    Dev->>Fac: esp_ota_set_boot_partition(ota_0)
    Dev->>Dev: esp_restart()
    Note over Dev: reboot → custom bootloader picks ota_0
    Dev->>Dev: back to V1 slow blink
```

---

## 🛠️ Building & Flashing

Prerequisites: an ESP-IDF environment (v5.3.2 recommended — see
[Development Container](#-development-container)).

```bash
# From inside the project
cd custom_bootloader_override

# Build the custom bootloader + application
idf.py build

# Flash and open the monitor (adjust PORT as needed)
idf.py flash monitor
```

On startup you should see the custom banner, e.g.:

```
[MY_CUSTOM_BOOTLOADER] ==================================================
[MY_CUSTOM_BOOTLOADER]   Welcome to Aakash's Secure Custom Bootloader!
[MY_CUSTOM_BOOTLOADER] ==================================================
[MY_CUSTOM_BOOTLOADER] Bootloader executing hand-off to Slot Index: 0
```

To produce the **V2 update image**, change `FIRMWARE_VERSION` to `2`, rebuild, and copy the
generated `build/bootloader_override_example.bin` to your server as `coffee_v2.bin`.

---

## 🐳 Development Container

> File: `.devcontainer/devcontainer.json`

A fully reproducible toolchain is provided via Docker:

```json
{
  "name": "ESP-IDF Docker Env",
  "image": "espressif/idf:v5.3.2",
  "customizations": { "vscode": { "extensions": ["espressif.esp-idf-extension"] } },
  "runArgs": ["--privileged"]
}
```

Open the folder in VS Code with the *Dev Containers* extension and everything (toolchain,
`idf.py`, OpenOCD) is ready — no local ESP-IDF install required. `--privileged` is needed so
the container can access the USB serial device for flashing.

---

## 🧪 Testing

> File: `custom_bootloader_override/pytest_custom_bootloader_override.py`

A `pytest-embedded` integration test boots the firmware on real hardware (or a simulator) and
asserts the expected log lines appear:

```python
@pytest.mark.supported_targets
@pytest.mark.generic
def test_custom_bootloader_impl_example(app: IdfApp, dut: Dut) -> None:
    welcome_message = app.sdkconfig['EXAMPLE_BOOTLOADER_WELCOME_MESSAGE']
    dut.expect_exact(welcome_message)
    dut.expect_exact('Application started!')
```

Run with:

```bash
cd custom_bootloader_override
pytest pytest_custom_bootloader_override.py
```

> Note: the `EXAMPLE_BOOTLOADER_WELCOME_MESSAGE` Kconfig option is currently commented out in
> `Kconfig.projbuild`; re-enable it (and the matching `ESP_LOGI` in `bootloader_start.c`) to
> make the test read the message dynamically.

---

## ⚙️ Configuration Cheat-Sheet

| Item | Where | Notes |
|------|-------|-------|
| Wi-Fi SSID / pass | `main/..._main.c` | Update for your lab network |
| OTA server IP | `main/..._main.c` `SERVER_IP` | Your Debian HTTP server |
| Firmware version | `main/..._main.c` `FIRMWARE_VERSION` | `1` = updater, `2` = updated |
| Status LED | `BLINK_GPIO` (2) | Onboard blue LED |
| Recovery button | `EXTERNAL_RECOVERY_BUTTON_GPIO` (4) | Active-low to GND |
| Partitions | `partitions.csv` | OTA A/B + nvs + otadata |
| Bootloader banner | `bootloader_start.c` | Edit the `ESP_LOGI` lines |
| Linker scripts | `bootloader_components/my_bootloader/CMakeLists.txt` | Native `bootloader.ld` |

---

## 🔀 Conditionally Override the Bootloader

You may keep the override only for certain targets. For example, to use the **stock** ESP-IDF
bootloader on `esp32c3` and the custom one everywhere else, gate the component in the
top-level `CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

if(${IDF_TARGET} STREQUAL "esp32c3")
    set(BOOTLOADER_IGNORE_EXTRA_COMPONENT "my_bootloader")
endif()

project(bootloader_override_example)
```

> The prefix `bootloader_components/` is omitted — use just the component name
> (`my_bootloader` here, or `main` in the classic example).

---

<p align="center">
  Built with ❤️ on the ESP32 · ESP-IDF v5.3.2
</p>
