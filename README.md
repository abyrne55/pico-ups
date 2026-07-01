# pico-ups

RP2040-based USB UPS emulator for the Meanwell DRDN20-12 redundancy module,
built on [pico-hid-ups](https://github.com/abyrne55/pico-hid-ups).

The DRDN20-12 monitors dual 12V power supplies but has no USB interface.
This firmware bridges the gap: it reads the module's alarm relays and
presents a standard USB HID UPS device, so NUT (`usbhid-ups`) can detect
a supply failure and trigger a graceful shutdown — even though there is no
actual battery.

## Hardware

- **Board**: [Waveshare RP2040-One](https://www.waveshare.com/rp2040-one.htm)
- **Redundancy module**: Meanwell DRDN20-12 (dual 12V supply with alarm relays)

### Wiring

| Pin  | Function |
|------|----------|
| GP0  | DRDN20-12 ALRM1 relay output (input, pull-down) |
| GP1  | DRDN20-12 ALRM2 relay output (input, pull-down) |
| GP9  | Mute button (input, pull-down) |
| GP10 | Buzzer output (active high) |
| GP16 | WS2812 LED (onboard) |

The DRDN20-12 alarm relays are normally open. Connect 3V3 to the ALRM_in
terminal — when a supply fails, the relay closes and the GPIO reads HIGH.

- **Both LOW** = AC OK (status: OL)
- **Either HIGH** = supply failure (status: OB)

### LED indicators

- **Green**: AC OK, USB mounted
- **Red**: alarm active, on battery
- **Purple**: alarm active but muted
- **Blue blink**: USB not mounted

### Buzzer

An alarm buzzer on GP10 sounds when either supply fails. The pattern is
three 1-second beeps with 1-second gaps, then 10 seconds of silence
(15-second cycle). Pressing the mute button on GP9 silences the buzzer
for the duration of the current alarm; it re-enables automatically when
the alarm clears.

The host can also control the buzzer via USB HID (Disabled / Enabled /
Muted). Setting it to Muted while no alarm is active has no effect — it
resets to Enabled immediately.

By default an active (self-oscillating) buzzer is assumed. To use a
passive buzzer instead, set `BUZZER_PASSIVE = true` in `main.cpp` — this
drives the pin with a 4 kHz PWM signal.

### Emulated UPS values

Since there is no real battery, the firmware reports fixed values:

| State      | Capacity | Runtime |
|------------|----------|---------|
| AC OK (OL) | 100%     | 3600 s  |
| Alarm (OB) | 50%      | 300 s   |

The host can request a graceful shutdown by sending a `DelayBeforeShutdown`
command, which sets the `ShutdownImminent` flag.

## Prerequisites

- [Pico SDK](https://github.com/raspberrypi/pico-sdk) (1.5+) at `../pico-sdk`
- [pico-hid-ups](https://github.com/abyrne55/pico-hid-ups) at `../pico-hid-ups`
- CMake 3.13+
- ARM GCC toolchain

## Build & flash

```bash
mkdir build && cd build
cmake ..
make -j$(nproc)
# Copy pico_ups.uf2 to the RP2040 in BOOTSEL mode
```

## CDC serial

Debug output is available on `/dev/ttyACM0`:

```bash
picocom --imap lfcrlf --noreset /dev/ttyACM0
```

Logs include:
- UPS status heartbeat every 10 seconds
- Alarm state changes (on battery / AC OK)
- Mute button presses and buzzer state transitions
- Host SET_REPORT commands (shutdown, audible alarm control)

## NUT configuration

```ini
[pico-ups]
    driver = usbhid-ups
    port = auto
    vendorid = 2E8A
    productid = 0005
```

## License

GPL-3.0 — see [LICENSE](LICENSE).
