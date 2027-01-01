# AGENTS.md

## Layout
- `arduino/` — PlatformIO firmware: `src/main.cpp` entrypoint; `src/app/` shared station logic; `include/hal/` HAL interfaces with per-platform implementations in `src/hal/{arduino,esp32,promicro,native}/`; `lib/aop/aop/` standalone MIFARE card-format/WAL C++ library; `wa/` Emscripten card-layout visualizer; `scripts/` host Python tools; `pcb/`, `enclosure/` hardware assets.
- `android/` — Jetpack Compose app (Gradle wrapper, JDK 17); `app/src/main/java/com/sakhnik/arduinopunch/card/PunchCard.kt` mirrors the card format.
- CI is the source of truth: `.github/workflows/{compile-sketch,cmake-multi-platform,build-wa,generate-apk}.yml` on push/PR to `main`. There is no root build or test script.

## Commands
- Firmware: `cd arduino && pio run -j3` builds all PlatformIO envs (`esp32c3`, `esp32c3-wifi`, `esp32c3-wifi-ota`, `promicro`, `native`, `native-dbg`); CI uploads `arduino/.pio/build/esp32c3/firmware.bin`.
- C++ unit tests: `./arduino/lib/aop/test.sh` — CMake build into `/tmp/aop-build` (Debug + ASan, `-DCMAKE_POLICY_VERSION_MINIMUM=3.5` for CMake 4; FetchContent pulls doctest v2.5.2 and fmt 10.2.1), then `ctest -V`. `--skip-tests` builds only; run a single case with `/tmp/aop-build/test-aop -tc="PunchCard Multiple Format"`.
- CI CMake variant: `cmake -B build -S arduino/lib/aop && cmake --build build && ctest -V --test-dir build` (Ubuntu gcc/clang, Windows MSVC).
- Full local pipeline in order: `cd arduino && make` → `pio run -e promicro`, `./build.sh` (calls `lib/aop/test.sh`), `pio run -e native`, `./wa/build.sh`, `pio run -e esp32c3 -j3`.
- Web app: `./arduino/wa/build.sh` (requires Emscripten `em++`; emits `arduino/wa/aop.js` + `aop.wasm`).
- Android: `cd android && ./gradlew test`, then `./gradlew build` / `./gradlew assembleDebug` (JDK 17, `local.properties` SDK path). `android/deploy.sh` rsyncs `app/release/app-release.apk`.

## Quirks and gotchas
- Run `git submodule update --init --recursive` before `promicro` builds: `platformio.ini` sets `boards_dir` and `board_build.variants_dir` inside `arduino/external/nicenano`; `scripts/dfu.py` invokes `arduino/external/nrf_dfu/dfu_cli.py`.
- Each `platformio.ini` env uses `build_src_filter` to select its HAL dirs; new files under `src/` are not compiled for every target. `native` uses ASan and needs host packages `pkg-config libglib2.0-dev libpulse-dev libcpp-httplib-dev` (plus `libsqlite3`).
- `esp32c3` disables USB CDC (`ARDUINO_USB_CDC_ON_BOOT=0`, `ARDUINO_USB_MODE=0`): programming/config/debug uses UART. `promicro` upload port defaults to `/dev/ttyACM0`; `esp32c3-wifi-ota` uses `espota`.
- Card layout is a cross-language contract between `arduino/lib/aop/aop/PunchCard.hpp`, `android/.../card/PunchCard.kt`, and `arduino/wa/aop.cpp` (compiled with `-DBUILD_WA=1`). `doc/design.md` describes an older 4-byte-per-punch layout and old source paths — trust the code.
- `arduino/test/README` is an unused PlatformIO stub; real C++ tests are in `arduino/lib/aop/`. Product docs: `doc/usage.uk.md`, `CHANGELOG.md`, `CHANGELOG.uk.md`, `TODO.md`.
- Host tools in `arduino/scripts/` need `pip install -r arduino/scripts/requirements.txt` (`bleak`, `intelhex`, `pyserial`); `sync-clock.py` supports serial (`-p`), TCP (`-t`), and BLE (`-b`).
- Firmware version `2.2.0` is duplicated in `arduino/platformio.ini` (`PROJECT_VERSION`) and `android/app/build.gradle.kts` (`versionName`); both embed short git revision at build time.
- Style per `.editorconfig`: LF, 4 spaces for `.kt/.ino/.cpp/.h`; `arduino/.astylerc` (mozilla style) is applied manually (command commented out in `arduino/build.sh`).
