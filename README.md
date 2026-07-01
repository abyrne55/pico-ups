# pico-ups

RP2040-based USB UPS emulator for the Meanwell DRDN20-12 redundancy module,
built on [pico-hid-ups](https://github.com/abyrne55/pico-hid-ups).

## Hardware

- **Board**: [Waveshare RP2040-One](https://www.waveshare.com/rp2040-one.htm)
- **Redundancy module**: Meanwell DRDN20-12 (dual 12V supply with alarm relays)

### Wiring

| Pin  | Function |
|------|----------|
| GP0  | DRDN20-12 ALRM1 relay output (input, pull-down) |
| GP1  | DRDN20-12 ALRM2 relay output (input, pull-down) |
| GP16 | WS2812 LED (onboard) |

The DRDN20-12 alarm relays are normally open. Connect 3V3 to the ALRM_in
terminal — when a supply fails, the relay closes and the GPIO reads HIGH.

- **Both LOW** = AC OK (status: OL)
- **Either HIGH** = supply failure (status: OB)

### LED indicators

- **Green**: AC OK, USB mounted
- **Red**: alarm active, on battery
- **Blue blink**: USB not mounted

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

Prints a heartbeat every 10 seconds and logs alarm state changes.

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
