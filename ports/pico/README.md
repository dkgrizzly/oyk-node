<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 KR4OYK - David Kuder -->

# OYK NODE — Raspberry Pi Pico (RP2040 / RP2350) Port

Embedded firmware port based on the Teensy TinyTMUX architecture targeting:

| Board (`PICO_BOARD`) | MCU | Flash | SRAM | PSRAM | Wireless / Bluetooth | Output UF2 |
|---|---|---|---|---|---|---|
| `pico_w` | RP2040 | 2 MB | 264 KB | None | Onboard CYW43439 | `oyk-pico-pico_w.uf2` |
| `pico2_w` | RP2350A | 4 MB | 520 KB | None | Onboard CYW43439 | `oyk-pico-pico2_w.uf2` |
| `waveshare_core2350b` | RP2350B | 16 MB | 520 KB | Auto (up to 8 MB, QMI CS=47) | Optional external RM2 (`CYW43_PIN_WL_DYNAMIC`) | `oyk-pico-waveshare_core2350b.uf2` |
| `pimoroni_pga2350` | RP2350B | 16 MB | 520 KB | 8 MB (QMI CS=47) | Optional external RM2 (`CYW43_PIN_WL_DYNAMIC`) | `oyk-pico-pimoroni_pga2350.uf2` |
| `picocalc_pico2_w` | RP2350A | 4 MB | 520 KB | 8 MB carrier SPI (`CS=GP20`) | Onboard CYW43439 | `oyk-pico-picocalc_pico2_w.uf2` |
| `picocalc_pico_w` | RP2040 | 2 MB | 264 KB | 8 MB carrier SPI (`CS=GP20`) | Onboard CYW43439 (16-color VT100) | `oyk-pico-picocalc_pico_w.uf2` |
| `picocalc_pico2` | RP2350A | 4 MB | 520 KB | 8 MB carrier SPI (`CS=GP20`) | None (`ser0` UART0 only) | `oyk-pico-picocalc_pico2.uf2` |
| `picocalc_pico` | RP2040 | 2 MB | 264 KB | 8 MB carrier SPI (`CS=GP20`) | None (`ser0` UART0 only, 16-color VT100) | `oyk-pico-picocalc_pico.uf2` |
| `picoterm_pico2_w` | RP2350A | 4 MB | 520 KB | None | Onboard CYW43439 (Mono VGA + Dual-Host USB) | `oyk-pico-picoterm_pico2_w.uf2` |
| `picoterm_pico_w` | RP2040 | 2 MB | 264 KB | None | Onboard CYW43439 (Mono VGA + Dual-Host USB) | `oyk-pico-picoterm_pico_w.uf2` |
| `picoterm_pico2` | RP2350A | 4 MB | 520 KB | None | None (`ser0`/`ser1` XON/XOFF + MicroUSB Host) | `oyk-pico-picoterm_pico2.uf2` |
| `picoterm_pico` | RP2040 | 2 MB | 264 KB | None | None (`ser0`/`ser1` XON/XOFF + MicroUSB Host) | `oyk-pico-picoterm_pico.uf2` |

## Hardware Capabilities

- **Operator Console**: USB-CDC serial (`115200` / virtual CDC) on standard Pico boards; standalone **320x320 IPS LCD (`SPI1` GP10..GP15, ST7365P/ILI9488) + STM32F103 I2C1 QWERTY keyboard (`0x1F`, GP6/7) + dual-PWM BEL audio (`GP26`/`GP27`)** on ClockworkPi PicoCalc (`4x8` 80x40 default, `Ctrl+Alt+F` toggle to `6x10` 53x32 zoomed with `Alt+H`/`Alt+L` horizontal panning, `Alt+Up/Down/Left/Right` LCD/keyboard backlights, and live STM32 `BAT:<n>%` status); or standalone **640x480 @ 60 Hz Monochrome VGA (`J1`: `VIDEO=GP18`, `VS=GP19`, `HS=GP21`)** rendering `80x25` text in a crisp `8x19` bitmap font with software 1-bit mouse cursor and monochrome `[ Label ]` / `[X]` / `ESC[7m` inverse-video controls on **picoTerm (`pT`)**. Supports DA1/DA2 terminal inquiry (`VT100`, `VT220`, `VT340`, `xterm-256color`), themes (`themes.cfg`), Node Settings (omitting Printer on PicoCalc & picoTerm), Add Interface 4-step wizard, Edit Interface, Edit Peer, Kick / Ban Users, Storage Manager (`FORMAT` confirmation), PSRAM Diagnostics, `VT100 Pass-Thru...` (`[V]` + `[passthru]` section for standalone or co-resident serial bridge on `Ctrl+A X/S/A/Z`), and `BOOTSEL` UF2 reboot (`reset_usb_boot`).
- **picoTerm (`pT`) Input & Mode Switch (`SW1`)**: Supports three mutually exclusive input subsystems with boot auto-detection (`PS/2 -> ADB -> USB-A -> USB-A Standby`) and debounced physical `SW1` (`GP6`, active-LOW) cycling (`Auto -> PS/2 -> USB-A -> ADB -> Auto`):
  - **PS/2**: Keyboard (`GP12 CLK` / `GP13 DAT`) and Mouse (`GP10 CLK` / `GP11 DAT`) at `125 MHz` sysclk.
  - **Apple Desktop Bus (ADB)**: Single-wire transceiver (`GP7`, KB addr 2 + Mouse addr 3) at `125 MHz` sysclk.
  - **USB-A Host (`J10`)**: `GP14` (`D+`) / `GP15` (`D-`) driven via standalone `Pico-PIO-USB` on `PIO1` supporting HID keyboards, mice, and USB hubs; dynamically switches sysclk to `120 MHz` (RP2040) or `240 MHz` (RP2350) with PIO-scaled ~25 MHz VGA pixel clock when USB-A mode is active.
- **picoTerm (`pT`) Simultaneous Dual-Host USB & Pin 40 VBUS Note**: The native TinyUSB Host stack runs exclusively on the carrier's **MicroUSB (`rhport 0`)** supporting `usb-cdc-serial` (CDC-ACM, FTDI, CP210x, CH34x for PPP or KISS) and `usb-cdc-net` (CDC-NCM / CDC-ECM Ethernet AXUDP + ARP responder), concurrently with standalone `Pico-PIO-USB` HID/Hub host on **USB-A (`J10`)**. Because the MicroUSB receptacle lacks a dedicated carrier boost regulator, connect regulated 5 V to **Pin 40 (`VBUS`)** (or use a powered USB hub / OTG Y-cable) when attaching bus-powered MicroUSB CDC devices to `pT`.
- **Hardware UARTs & Flow Control**: Standard Pico boards expose `ser0` (`uart0` TX=0/RX=1/CTS=2/RTS=3) and `ser1` (`uart1` TX=4/RX=5/CTS=6/RTS=7). ClockworkPi PicoCalc targets expose `ser0` (`uart0` TX=0/RX=1 without CTS/RTS) because `GP2..GP7` are wired to SPI PSRAM + I2C1. **picoTerm (`pT`)** exposes two 3-pin UARTs without hardware CTS/RTS (`ser0` = `uart0` TX=0/RX=1, `ser1` = `uart1` TX=8/RX=9) and defaults to software `flow = xonxoff` (512 B RX ring thresholds at 75%/25% + 5 s TX XOFF watchdog + PPP LCP ACCM `0x000A0000`).
- **Optional Raspberry Pi RM2 Radio (`waveshare_core2350b` & `pimoroni_pga2350`)**: Dynamically configures CYW43 SPI pins (`REG_ON=23, DATA=24, CS=25, CLK=29`). If the RM2 module is not attached, initialization degrades cleanly with non-fatal status `"RM2 ABSENT (non-fatal)"` while USB console, UART0/1, PSRAM, and storage continue running normally.
- **Storage & PSRAM**: Optional SPI0 microSD (`SCK=18, TX=19, RX=16, CS=17` on Pico/PicoCalc; `SCK=2, TX=3, RX=4, CS=5` on `picoTerm`) falling back cleanly to a QSPI flash partition (`flash_safe_execute`), plus RP2350 QMI / PicoCalc SPI PSRAM with SRAM fallback.

## Building

Opt-in CMake option `BUILD_PICO_PORT` (default `OFF`):

```bash
cmake -S . -B build-pico-host -DBUILD_PICO_PORT=ON
cmake --build build-pico-host --target oyk-pico -j
```

Or build a single board directly:

```bash
cmake -S ports/pico -B build-core2350b -DPICO_BOARD=waveshare_core2350b
cmake --build build-core2350b -j
```
