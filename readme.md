# Embedded Systems Lab Workspace

Personal working tree for the KAIST EE40014 (EE414) *Embedded Systems* labs and course
project.

This repository is a full checkout of the **Nordic nRF5 SDK v17.1.0** with
per-lab project folders added under `examples/`. The SDK itself is left
untouched; all work lives in self-contained project folders (see
[Design principle](#design-principle)).

---

## Labs

Overall goal: build a simple **smartwatch** on the Arduino Nano 33 BLE Sense.
Each lab runs 2–3 weeks; deliverables are a demo video and a short report
(≤ 3 pages, except Lab 0 which has no report).

| Lab | Title | Objective |
|---|---|---|
| Lab 0 | Environment setup | Toolchain + J-Link, flash `blinky`, alternate red/blue LED every 0.5 s |
| Lab 1 | Interacting with the world | Read/write the proximity sensor and LED over I2C |
| Lab 2 | Show me the display | Drive an external OLED |
| Lab 3 | Clock ticking | Implement a clock using a hardware timer |
| Lab 4 | Go wireless | Bluetooth Low Energy connectivity |

---

## Hardware

### Target board — Arduino Nano 33 BLE Sense Rev2

| | |
|---|---|
| MCU | Nordic **nRF52840** (module: u-blox NINA-B306) |
| Core | ARM **Cortex-M4F** @ 64 MHz |
| Flash / RAM | 1 MB / 256 KB |
| Operating voltage | **3.3 V** (do **not** feed higher-voltage signals, e.g. RS-232 at 12 V) |
| Radio | Bluetooth 5 / BLE, IEEE 802.15.4 |
| On-board sensors | IMU, microphone, light/gesture/proximity, barometric pressure, temperature, humidity |
| I/O | 14 digital, 8 analog; UART / SPI / 2× I2C (TWI) |
| Debug | SWD via test points on the board underside (pogo-pin jig) |

Development targets Nordic's **PCA10056** (nRF52840 DK) example projects — same
MCU, flash-compatible with the board after minor fixes (see [Porting notes](#porting-notes)).

### Toolchain

| Tool | Version |
|---|---|
| SEGGER Embedded Studio (SES) | v8.30a + *nRF CPU Support Package* v8.48 (Package Manager) |
| SEGGER J-Link Software & Documentation Pack | latest |
| Nordic nRF5 SDK | **17.1.0** (`nRF5_SDK_17.1.0_ddde560`) |

Arduino IDE and `arduino.h`-style libraries are not used — everything goes
through the MCU-vendor toolchain and direct register / SDK access.

---

## nRF5 SDK v17.1.0 specification

| | |
|---|---|
| Version | 17.1.0 (package hash `ddde560`) |
| Release date | August 2021 |
| License | see `documentation/licenses.txt` / `licenses.html` |

**SoftDevices bundled** (`components/softdevice/`):

| SoftDevice | Version | Role |
|---|---|---|
| MBR | 2.4.1 | Master Boot Record |
| S112 | 7.2.0 | BLE peripheral (nRF52810/11/20/32) |
| S113 | 7.2.0 | BLE peripheral, low-RAM |
| S122 | 8.0.0 | BLE central |
| S132 | 7.2.0 | BLE central/peripheral (nRF52832) |
| S140 | 7.2.0 | BLE central/peripheral + mesh (nRF52840/33/11) |

**Toolchains Nordic used to verify this release:**

- ARM: MDK-ARM 5.25
- GCC: GCC ARM Embedded 9-2020-q2 (`Makefile.posix` default: `arm-none-eabi` 9.3.1)
- IAR: IAR Embedded Workbench 7.80.4
- SES: SEGGER Embedded Studio 5.42a *(this workspace uses a newer SES — see porting notes)*

**Notable in 17.1.0:** support for nRF52820 rev 3, nRF52832 rev 3, nRF52833
rev 2, nRF52840 rev 3 (programming needs nrfjprog ≥ v10.13); nrf_oberon v3.0.8;
Mbed TLS v2.16.10.

### Repository layout

```
components/        SDK libraries, drivers, BLE stack, SoftDevice hex images
config/            per-SoC SES / linker configuration
documentation/     release notes, license text, offline docs
examples/          Nordic example projects + this workspace's lab folders
external/          third-party sources (FreeRTOS, lwIP, mbedTLS, nrf_cc310, …)
external_tools/    helper tools
integration/       nRFx / MDK integration layer
modules/           nrfx MCU peripheral drivers
```

---

## Design principle

> **Do not modify SDK templates.** Create a dedicated project folder and keep all
> changes inside it.

There is no blank template in the SDK. Start from the closest example (usually
`examples/peripheral/blinky/pca10056/blank/ses/`), copy it into a new folder, and
make it self-contained:

- fix the relative include/source paths in the copied `.emProject`;
- factor the repeated `../../../..` into a single `SDK_ROOT` project macro;
- add a board-selection define instead of editing `boards.c` / `boards.h`; this can be done by adding the following definition:
    ```xml
    c_preprocessor_definitions="CUSTOM_BOARD_INC=arduino_nano_33_ble;"
    ```

    in the `.emProject` file.
- drop `.emProject` entries the project does not use.

Lab project folders live under `examples/peripheral/` as
`ee414_lab<N>_<id>_<name>/`.

### Porting notes

- **Memory config for the Nano board:** in `flash_placement.xml`, remove the
  `size="0x4"` attributes on the `.text` and `.rodata` sections.
- **Debugger:** Project → Options → Debug → Debugger → *Target Connection = J-Link*.
- **SES ≥ 5 project compatibility:** rename the `RAM` MemorySegment to `RAM1` in
  `flash_placement.xml` and update `linker_section_placements_segments` in the
  `.emProject` to match (see `documentation/release_notes.txt`).

---

## Build / flash / debug (SES)

1. Connect the board with **both** the J-Link (SWD) and the micro-USB cable (power).
2. Open the project's `ses/<name>.emProject` in SEGGER Embedded Studio.
3. Confirm *Target Connection = J-Link* in the project options.
4. **Build → Build and Debug** (`F5`) — SES compiles, flashes over SWD, resets
   the MCU and halts at `main()`.
5. Set breakpoints on line numbers, `F5` to run, `F10` to step.

GCC/Makefile projects (where present): `make -C <project>/armgcc`, then
`make flash` / `nrfjprog`.

---

## Repository hygiene

`.gitignore` keeps IDE / agent state and build artifacts out of version control:

- OS cruft (`.DS_Store`, `Thumbs.db`);
- editor / AI-agent state (`.vscode/`, `.idea/`, `.claude/`, `.codex/`, `.omc/`, `.omx/`);
- SES per-user session files (`*.emSession`) — the `*.emProject` manifest stays tracked;
- build output directories (`_build/`, `Output/`) and stray compiler files
  (`*.o`, `*.d`, `*.map`, `*.lst`, …).

`*.hex`, `*.bin`, `*.a` and `*.lib` are **intentionally tracked** — the SDK ships
prebuilt SoftDevice images and static libraries required to build and flash.
