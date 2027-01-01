# Arduin-O-Punch

Arduin-O-Punch is an orienteering control-station system based on MIFARE Classic 1K cards. Battery-powered stations at checkpoints stamp cards; an Android app prepares cards before the start, reads results after the finish, and uploads them to [o-event](https://github.com/sakhnik/o-event). Firmware, Android, and a browser card-layout visualizer all share one on-card binary format.

This document explains the design for someone new to the codebase. For exact build/test commands, environment flags, and repository quirks, see [AGENTS.md](AGENTS.md); for operator instructions, see [doc/usage.uk.md](doc/usage.uk.md) (Ukrainian) and [CHANGELOG.md](CHANGELOG.md).

## System context

```mermaid
flowchart LR
    Card["MIFARE Classic 1K card"]
    Station["Station firmware<br/>ESP32-C3 / nRF52840 / native sim"]
    Android["Android app<br/>Jetpack Compose"]
    Event["o-event<br/>results backend"]
    Host["Host tools<br/>arduino/scripts/*.py"]
    Web["WA card-layout visualizer<br/>Emscripten"]

    Card <-->|"MFRC522 over SPI"| Station
    Card <-->|"Android NFC"| Android
    Android -->|"HTTP JSON"| Event
    Android <-->|"BLE shell GATT"| Station
    Host <-->|"UART / TCP / BLE shell"| Station
    Web -.->|"compiled from same C++<br/>PunchCard code"| Card
```

The central design idea: **the shell CLI is the single control plane** for a station, regardless of whether it arrives over UART, BLE GATT, telnet-like TCP, or the native simulator's sockets. Every transport feeds the same `Shell` parser in [arduino/src/app/Shell.cpp](arduino/src/app/Shell.cpp).

## Firmware architecture

[arduino/src/main.cpp](arduino/src/main.cpp) constructs a fixed global object graph (`Buzzer`, `Settings`, `OutMux`, `Shell`, `Bluetooth`, `Network`, `Operation`) and runs `setup()` / `loop()` (with a `main()` harness under `NATIVE`). `Operation` owns `Puncher`, which performs the card work.

```mermaid
flowchart TB
    Loop["loop()"] --> Serial["HAL::Serial → Shell::PutChar"]
    Loop --> Op["Operation::Loop()"]
    Op --> Punch["Puncher::Punch() ×2"]
    Punch --> Mifare["HAL::Mifare → MFRC522"]
    Punch --> CardLib["AOP::PunchCard<br/>lib/aop/aop/"]
    Punch --> Rec["AOP::Recorder"]
    Op --> Snooze["CheckSnooze()"]
    Snooze --> Platform["HAL::Platform<br/>CPU freq / light / deep sleep"]
    Shell --> Settings
    Shell --> Op
    Settings --> Prefs["HAL::Prefs (NVS / LittleFS / SQLite)"]
    Settings --> RTC["HAL::RTC (DS3231) + AOP::TZ"]
    Shell --> Out["OutMux"]
    Out --> Serial
    Out --> BLE["Bluetooth impl"]
    Out --> Net["Network impl"]
```

Hardware access is isolated behind the interfaces in [arduino/include/hal/](arduino/include/hal/): `platform`, `mifare`, `prefs`, `rtc`, `gpio`, `serial`, `time`, `task`, `queue`, `mutex`. Each PlatformIO environment selects its implementation directories via `build_src_filter` in [arduino/platformio.ini](arduino/platformio.ini) — `src/hal/arduino/` supplies FreeRTOS wrappers, and `src/hal/{esp32,promicro,native}/` supplies the rest. On `native`, [arduino/src/hal/native/mifare.cpp](arduino/src/hal/native/mifare.cpp) is a TCP server speaking a small binary protocol to [arduino/scripts/mifare_card.py](arduino/scripts/mifare_card.py), so firmware can be developed without physical hardware.

### Operation modes and power

Stations spend most of their life asleep or in low-power Eco mode. [arduino/src/app/Operation.cpp](arduino/src/app/Operation.cpp) implements the mode transitions; a **service card** (card ID 0) cycles through them in the field.

```mermaid
stateDiagram-v2
    [*] --> BLE: default key (snooze disabled until key set)
    [*] --> Eco: configured key
    Active --> Eco: t-act timeout (default 10 min)
    Active --> BLE: service card
    Eco --> BLE: service card
    Eco --> Sleep: t-eco timeout (default 180 min)<br/>and ActivityCounter idle
    Eco --> Eco: 500 ms light sleep,<br/>RFID MOSFET off
    BLE --> WiFi: service card (ENABLE_WIFI)
    BLE --> Eco: service card / 120 s inactivity
    WiFi --> Eco: service card / 120 s inactivity
    Sleep --> Active: shake wake / reset
```

`TransitionTo()` accounts time per mode in `timeStats` (persisted across deep sleep), sets CPU frequency via `HAL::Platform::SetPowerNormal()` (10 MHz on ESP32) or `SetPowerRadio()` (80 MHz), and powers down the previous radio. `ActivityCounter` ([arduino/src/app/ActivityCounter.hpp](arduino/src/app/ActivityCounter.hpp)) is an atomic busy counter that also includes queued buzzer melodies ([arduino/src/app/Buzzer.cpp](arduino/src/app/Buzzer.cpp)), preventing the main loop from entering deep sleep while audio is pending. Platform sleep details live in [arduino/src/hal/esp32/platform.cpp](arduino/src/hal/esp32/platform.cpp) (GPIO wake, pin hold, `RTC_DATA_ATTR` boot log) and [arduino/src/hal/promicro/platform.cpp](arduino/src/hal/promicro/platform.cpp) (nRF52 System OFF, `GPREGRET2`, SAADC battery voltage).

### Connectivity

- **BLE** ([arduino/src/app/Bluetooth.hpp](arduino/src/app/Bluetooth.hpp), [arduino/src/esp32/Bluetooth.cpp](arduino/src/esp32/Bluetooth.cpp), [arduino/src/promicro/Bluetooth.cpp](arduino/src/promicro/Bluetooth.cpp)): one GATT shell service (`16404bac-eab0-422c-955f-fb13799c00fa`) with stdin/stdout characteristics, advertised as `"AOP <stationId>"`. ESP32-C3 uses NimBLE + `BLEOTA`; Pro Micro uses Adafruit Bluefruit + `BLEDfu`.
- **WiFi** ([arduino/src/esp32/Network.cpp](arduino/src/esp32/Network.cpp), compiled only with `ENABLE_WIFI=1`): shell on TCP port 23, mDNS, HTTP UI and `/update`, `/settings`, `/record`, `/clock` endpoints on port 80, and ArduinoOTA. Static web assets are generated into [arduino/include/WebUI.hpp](arduino/include/WebUI.hpp).
- **Output multiplexing** ([arduino/src/app/OutMux.cpp](arduino/src/app/OutMux.cpp)): forwards commands to serial and at most one network client; serial is disabled if a write stalls >100 ms so a disconnected terminal cannot block BLE/TCP.

## Card format: the cross-language contract

The on-card layout is defined in [arduino/lib/aop/aop/PunchCard.hpp](arduino/lib/aop/aop/PunchCard.hpp) and [arduino/lib/aop/aop/Punch.hpp](arduino/lib/aop/aop/Punch.hpp), mirrored in [android/app/src/main/java/com/sakhnik/arduinopunch/card/PunchCard.kt](android/app/src/main/java/com/sakhnik/arduinopunch/card/PunchCard.kt) and [android/app/src/main/java/com/sakhnik/arduinopunch/card/Punch.kt](android/app/src/main/java/com/sakhnik/arduinopunch/card/Punch.kt), and exercised directly by [arduino/wa/aop.cpp](arduino/wa/aop.cpp) (Emscripten bindings to the actual C++ library). `doc/design.md` documents an older 4-byte-per-punch layout and is obsolete — trust the code.

MIFARE Classic 1K = 16 sectors × 4 blocks × 16 bytes, default key `FF FF FF FF FF FF`, access bits `FF 07 80` (KeyB usable as data). KeyB of sector 0's trailer (`INDEX_KEY_BLOCK = 3`) holds the little-endian card ID at bytes 10–11, the active WAL start sector at byte 12, and the previous start sector at byte 13. Special IDs: `SERVICE_CARD = 0`, `DEBUG_CARD = 0xffff`; station IDs include `CLEAR_STATION = 0`, `CHECK_STATION = 1`, `START_STATION = 10`, `FINISH_STATION = 255`.

**Dual-header write-ahead log.** Each WAL sector has two header copies in blocks 1 and 2 (block 3 is the trailer). A header holds an 8-bit punch count, four station IDs, a 3-byte little-endian absolute timestamp for the first punch in the block, and signed 2-byte deltas for the remaining three punches (4 punches/block, 12/sector, `GetMaxPunches() = 184`). Completed 4-punch blocks are archived into subsequent data blocks.

```mermaid
sequenceDiagram
    participant P as PunchCard::Punch
    participant H2 as header2 (block 2)
    participant H1 as header1 (block 1)
    P->>H2: write updated header FIRST
    P->>H1: write updated header SECOND
    Note over P,H1: _RecoverHeader(): header1 wins if valid,<br/>else header2 (UNCONFIRMED state),<br/>missing copy is rewritten; both invalid → DATA_CORRUPTED
```

This ordering makes interrupted writes recoverable on cheap cards that occasionally fail a block write. Formatting ([arduino/lib/aop/aop/PunchCard.cpp](arduino/lib/aop/aop/PunchCard.cpp), `Format()` / `_PickKeysToSectors()`) scans sectors trying the previous sector's key, default key, current key, then `known-keys` from [arduino/src/app/Settings.cpp](arduino/src/app/Settings.cpp), and advances the WAL start sector cyclically so punches from the previous run survive reformatting. `ReadOut(count, ...)` walks successive runs, using a 64-bit `MarkedBlocksT` bitset to stop at overwritten blocks.

Two auxiliary mechanisms build on this format:
- **Debug card** (`0xffff`): `ICallback::GetDebugInfo()` implemented in `Puncher::DoPunch()` ([arduino/src/app/Puncher.cpp](arduino/src/app/Puncher.cpp)) serializes time-in-mode stats and platform-provided diagnostics into a versioned blob (`v1`, with legacy `v0` parsing) stored on the card via `_WriteString()`. Diagnostics are polymorphic: `Operation::GetStats()` pulls boot count/reset reason, platform name, per-mode currents, and battery voltage from `HAL::Platform` ([arduino/include/hal/platform.hpp](arduino/include/hal/platform.hpp), [arduino/src/app/Stats.hpp](arduino/src/app/Stats.hpp)), and [android/app/src/main/java/com/sakhnik/arduinopunch/card/DebugInfo.kt](android/app/src/main/java/com/sakhnik/arduinopunch/card/DebugInfo.kt) parses the same format without platform-specific branching.
- **Station recorder** ([arduino/lib/aop/aop/Recorder.cpp](arduino/lib/aop/aop/Recorder.cpp)): a static 10000-entry ring of `(card, delta_seconds)` reconstructed backwards by `List()`; exposed via shell commands `rec` and `rec <card>`.

**Clocks and DST.** The DS3231 is assumed to hold standard time EET (UTC+2); [arduino/lib/aop/aop/TZ.hpp](arduino/lib/aop/aop/TZ.hpp) implements Europe/Kyiv DST rules (last Sunday of March 03:00 → EEST, last Sunday of October 04:00 EEST → EET). `Settings::GetDateTime()` converts RTC time to local time; `SetClock()` / `SetDateTime()` convert back via `TZ::ToStandard()`. Card punch timestamps are 3-byte seconds since midnight (`& 0xffffff`); only the shell's `clock` value adds `HAL::Millis() % 1000` millisecond digits, which are useful for short-interval comparisons rather than an absolute subsecond RTC reading.

### Why these decisions were made

Git history explains several non-obvious designs (verified in diffs, not just commit titles):

- **Dual-header WAL, deltas, cyclic formatting** (`51bc7b3`, `220ddb4`, `924bcb2`): cheap MIFARE cards occasionally lose a block write, and stations are not perfectly clock-synchronized. The original 4-byte-per-punch header with an XOR checksum (`d67cd25`) was replaced by two header copies plus signed deltas; randomized WAL start sectors were later replaced by deterministic rotation so the previous run's punches remain readable. `doc/design.md` still describes the original layout.
- **Shell as the only control plane** (`916e1f6`, `fe51c97`, `6e31b80`): service cards that carried station keys and clock offsets, and a separate BLE configuration GATT service, were both removed in favour of one CLI over every transport. `Settings::{Subscribe,Unsubscribe,NotifyWatchers}` in [arduino/src/app/Settings.hpp](arduino/src/app/Settings.hpp) are leftover watcher machinery with no remaining callers.
- **HAL and standalone `lib/aop`** (`a824a99`, `0a32ae6`, `016679f`, `3911799`, `d42bf40`): introduced to add nRF52840 and a hardware-free `native` target without duplicating app logic. This is also why the card library has no Arduino headers and is shared by tests, Android interoperability checks, and Emscripten.
- **External storage and internal RTC were tried and dropped**: AT24C32 EEPROM (`82a4cab` → `774322c`) and ESP32 `ESP32Time` (`5d74b4c`) were replaced by NVS/LittleFS/SQLite preferences, an in-RAM `Recorder`, and the DS3231 (`0753c91`, partly because ESP32 boot-strap pin 9 hurt deep-sleep power). AVR support (`01ba85b`), AVR `LowPower` sleep (`288a84a`), and an nRF passive piezo buzzer (`d00c0a8` → `6f1f8b6`) were likewise reverted.

## Android app

[android/app/src/main/java/com/sakhnik/arduinopunch/MainActivity.kt](android/app/src/main/java/com/sakhnik/arduinopunch/MainActivity.kt) wires `CardViewModel` to `RepositoryImpl` (DataStore preferences) and `NfcController` ([android/app/src/main/java/com/sakhnik/arduinopunch/card/NfcController.kt](android/app/src/main/java/com/sakhnik/arduinopunch/card/NfcController.kt)), which uses `enableReaderMode` + `MifareClassic` via `MifareImpl` and plays `ok.mp3`/`fail.mp3`. [android/app/src/main/java/com/sakhnik/arduinopunch/AppScreen.kt](android/app/src/main/java/com/sakhnik/arduinopunch/AppScreen.kt) hosts card routes (`FORMAT`, `PUNCH`, `READ`, `RESET`) and station screens.

- [android/app/src/main/java/com/sakhnik/arduinopunch/card/Uploader.kt](android/app/src/main/java/com/sakhnik/arduinopunch/card/Uploader.kt) posts readout data as JSON (`stationNumber`, `cardNumber`, `checkTime`, `startTime`/`finishTime` with `0xEEEE` sentinel, `punches` array); `CardViewModel` can upload automatically on single-run readout and exports/imports settings as YAML via SnakeYAML.
- [android/app/src/main/java/com/sakhnik/arduinopunch/station/StationViewModel.kt](android/app/src/main/java/com/sakhnik/arduinopunch/station/StationViewModel.kt) is a BLE central for the same GATT shell service: sends `\r\n`-terminated commands, reads CRLF/framed responses, sets the station key, and synchronizes the station clock with round-trip latency compensation.

## Build and test

There is no root build script; each subsystem builds independently. Exact commands, flags, and prerequisites are in [AGENTS.md](AGENTS.md), and the executable CI definitions are in [.github/workflows/](.github/workflows/).

| Layer | Starting point | What it verifies |
|---|---|---|
| Card/WAL C++ library | `./arduino/lib/aop/test.sh` ([test.sh](arduino/lib/aop/test.sh)) | doctest suite for `PunchCard`, `Punch`, `Recorder`, `RingBuf`, `TZ`; builds `aop-cli` and `aop-tui` too |
| Firmware | `cd arduino && pio run -j3` | All PlatformIO environments, including the `native` simulator and both MCU targets |
| Android | `cd android && ./gradlew test` | JUnit card/logic tests; [PunchCardTest.kt](android/app/src/test/java/com/sakhnik/arduinopunch/PunchCardTest.kt) invokes `aop-cli` to verify C++/Kotlin format interoperability |
| Web visualizer | `./arduino/wa/build.sh` | Compiles `lib/aop/aop/*.cpp` to `aop.js` + `aop.wasm` with Emscripten |

For hardware-free firmware work, run the `native` environment together with [arduino/scripts/mifare_card.py](arduino/scripts/mifare_card.py) (virtual card talking to `HAL::Mifare`'s TCP server). Host utilities in [arduino/scripts/](arduino/scripts/) cover clock sync, BLE serial, BLE OTA (`bleota.py`), and nRF DFU (`dfu.py`); install their Python dependencies from `arduino/scripts/requirements.txt`.

## Known limitations

From [TODO.md](TODO.md) and source inspection:

- **Clock sync precision**: ~ -100 ms via BLE; `Settings::GetClock()` has no true subsecond resolution ([arduino/src/app/Settings.cpp](arduino/src/app/Settings.cpp), `TODO: subsecond resolution`).
- **Card reset on station firmware** is not implemented; Android has a `RESET` route, and a dedicated clear station (`id 0`) formats cards instead.
- **No special card to put stations to sleep**; stations rely on inactivity timeouts.
- **`known-keys` input is line-length limited** in the shell.
- **`dfu.py` sometimes fails to reset the board after an update.**
- **Generated and stale assets**: [arduino/include/WebUI.hpp](arduino/include/WebUI.hpp) is autogenerated (do not hand-edit), [doc/design.md](doc/design.md) describes an obsolete card layout, and [arduino/test/README](arduino/test/README) is an unused stub.
- **Development and branch state**: the project is still "In development" ([README.md](README.md)). The `nrf` branch is ahead of `main` with nRF52840 Pro Micro support, deep sleep, debug-card stats v1, battery voltage, default-key BLE activation, and UART-over-USB-CDC replacement ([CHANGELOG.md](CHANGELOG.md)); CI workflows target `main`. Experimental `zephyr` (Zephyr RTOS port) and `liion` (buck-boost hardware) branches are unmerged.
