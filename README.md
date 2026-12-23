# Hall sensor module

A custom sensor module designed to read a key made of four magnets, using
SC4011 Hall sensors and a CH32V003J4M6. The CH32V003J4M6 may seem like
overkill, but it offers two advantages:

- The firmware can be updated.
- I2C addresses are configured in software, offering a wider range than a
  resistor-based selection while using less board space.

This project contains an Arduino-compatible library and three separate
PlatformIO programs:

- **Hall module:** a CH32V003J4M6 reads four analog Hall sensors through a
  74HC4052 multiplexer and exposes raw ADC measurements as an I2C slave.
- **Example controller:** a classic Arduino Nano (ATmega328P) reads the module
  as an I2C master and prints the results over USB serial.
- **Version example:** a separate Nano program reads and prints the module's
  firmware version.

The module does not interpret magnetic field strength or polarity. The ADC
has 10-bit resolution; values range from 0 to 1023.

## Hardware

The module, multiplexer and sensors operate from either 3.3 V or 5 V, sharing
a common ground. The 74HC4052 has VCC at the supply voltage, GND and VEE at
ground, and /E grounded.

| CH32V003J4M6 SOP-8 pin | Signal | Connection |
| --- | --- | --- |
| 1 | PD6 (also PA1) | Multiplexer S0, pin 10 |
| 2 | VSS | Ground |
| 3 | PA2 | Multiplexer S1, pin 9 |
| 4 | VDD | 3.3 V or 5 V |
| 5 | PC1 / SDA | I2C SDA |
| 6 | PC2 / SCL | I2C SCL |
| 7 | PC4 / ADC channel 2 | Multiplexer 1Z, pin 13 |
| 8 | PD1 / SWIO | Programming interface; also shared with PD4 and PD5 |

Each SC4011 sensor has VCC on pin 1, ground on pin 2 and output on pin 3.
Connect their outputs to the multiplexer:

| Sensor | Input | Multiplexer pin | S1 | S0 |
| --- | --- | --- | --- | --- |
| 1 | 1Y0 | 12 | 0 | 0 |
| 2 | 1Y1 | 14 | 0 | 1 |
| 3 | 1Y2 | 15 | 1 | 0 |
| 4 | 1Y3 | 11 | 1 | 1 |

## Module firmware

The WCH none-OS SDK configures PC1/PC2 as the hardware I2C slave and PC4 as
ADC channel 2. PD6 and PA2 drive the multiplexer. The internal oscillator is
used so the oscillator pins can be used as GPIO.

The main loop scans sensors 1 through 4. For each sensor it sets S0/S1, waits
approximately 20 microseconds, discards one ADC conversion, and averages eight
conversions (rounded to the nearest ADC count). This reduces measurement noise
without changing the zero-field reference or magnetic polarity. A complete
scan is published as four `uint16_t` values in a short interrupt-protected
section. The first scan completes before the I2C slave is enabled.

I2C event and error interrupts handle communication without performing ADC
conversions. At the start of a master read, the interrupt handler copies the
last complete scan into an eight-byte snapshot. This snapshot cannot change
during that read. The four sensor readings are sequential, not simultaneous.
The slave sends the first byte on address match, then waits for each byte's
ACK (BTF interrupt) before sending the next, using hardware clock stretching.
It does not preload a byte that could remain after a short read. Event/error
interrupts remain enabled between transactions; only buffer interrupts are
disabled while transmitting or idle. The master's final NACK is normal, not
a bus fault. Bus errors, arbitration loss and overrun reset the slave I2C
peripheral so a subsequent transaction can start cleanly.

## I2C protocol

The default 7-bit address is `0x12`, at 100 kHz. Set `I2C_ADDRESS` in the
shared `build_flags` in `platformio.ini` when building the module and its Nano
examples. Valid addresses are `0x08` through `0x77`. The module rejects reserved
addresses at compile time; the library reports them as `InvalidAddress`. The SDK
receives the address shifted left internally; the master uses the unshifted
7-bit address.

The register map contains the ADC readings and a separate firmware version.
Each value is an unsigned 16-bit integer in little-endian order:

| Register offset | Data |
| --- | --- |
| 0, 1 | Sensor 1: low byte, high byte |
| 2, 3 | Sensor 2: low byte, high byte |
| 4, 5 | Sensor 3: low byte, high byte |
| 6, 7 | Sensor 4: low byte, high byte |
| `0x10`, `0x11` | Firmware version: low byte, high byte |

To read a full scan, write the register pointer `0x00`, issue a repeated START,
read exactly eight bytes, then NACK the last byte and send STOP. To read the
firmware version, write the register pointer `0x10`, issue a repeated START,
read two bytes, then NACK and send STOP. Reconstruct the version as
`low | (high << 8)`. The current version is the integer `FIRMWARE_VERSION`
defined in `src/sensor.c`, initially 1. AI-assisted changes to that file must
increment it as specified in `.github/copilot-instructions.md`.

Reads beyond either contiguous region return `0xFF`; they do not skip the
gap between the sensor and version registers.
Writing a valid pointer followed by STOP also preserves the selected offset.
Invalid pointer writes are rejected; STOP restores address acknowledgement.
Older firmware does not implement the version register, so the version example
requires a module flashed with firmware that supports it.

## Arduino library

The root `library.json` exports the driver for PlatformIO. After publishing
this repository, add its actual Git URL to another project's `platformio.ini`:

```ini
lib_deps =
    https://github.com/MonCompte/XXXX.git
```

The URL above is only an example. For Arduino IDE, copy the
`lib/MagnetKeySensor` directory into the sketchbook's `libraries` directory.
The library uses the Arduino framework and `Wire` on Arduino and ESP32.

```cpp
#include <Wire.h>
#include <MagnetKeySensor.h>

MagnetKeySensor sensor(Wire, 0x12);
MagnetKeySensor otherSensor(Wire, 0x13);

void setup() {
    Serial.begin(115200);
    Wire.begin();               // On ESP32, Wire.begin(sda, scl) can be used.
    Wire.setClock(100000);
}

void loop() {
    MagnetKeySensor::Measurements scan;
    MagnetKeySensor::Error error = sensor.readMeasurements(scan);
    if (error == MagnetKeySensor::Error::Ok) {
        for (uint8_t i = 0; i < MagnetKeySensor::SENSOR_COUNT; ++i) {
            Serial.println(scan.values[i]);
        }
    } else {
        Serial.print("Sensor read error: ");
        Serial.println(static_cast<uint8_t>(error));
    }

    uint16_t version;
    error = otherSensor.readFirmwareVersion(version);
    if (error == MagnetKeySensor::Error::Ok) {
        Serial.println(version);
    } else {
        Serial.print("Version read error: ");
        Serial.println(static_cast<uint8_t>(error));
    }
    delay(1000);
}
```

The constructor accepts a `TwoWire&` and an unshifted address; both default to
`Wire` and `0x12`. Each instance keeps its own address and bus. For several
modules on one bus, flash each module separately with a distinct `I2C_ADDRESS`
before connecting them together. The library cannot change a module's address.
Separate buses may reuse an address.

Initialize and configure the bus in the application before reading. The library
does not call `begin`, `end`, `setClock` or configure timeouts, retry, reset the
bus, or print to Serial. The application owns timeout and recovery policy;
some Wire implementations may block without a configured timeout. The module
is configured for 100 kHz. Do not interleave transactions on the same Wire bus:
applications using tasks or interrupts must serialize access with other bus
users, including the complete pointer-write/read sequence.

Each call returns `Error::Ok`, `InvalidAddress`, `WriteFailed`, `AddressNack`,
`DataNack`, `Timeout`, `TransmissionFailed`, `ShortRead`, or
`InvalidMeasurement`. `Timeout` corresponds to Wire transmission status 5;
depending on the core, a read timeout may instead appear as `ShortRead` or a
generic transmission failure. Wire status 2 is an address NACK, not an invalid
register value. The output is unchanged on failure. Scan values outside
0..1023 are rejected. The version is an unrestricted 16-bit value; a successful
read alone cannot prove that older firmware implements the version register.

Both Nano examples configure Wire with a 25 ms timeout, report failures and
retry up to three times with a 2 ms pause, without resetting the shared bus.
They print only successful reads, once per second. Hardware recovery may require
application-specific intervention; restarting the master cannot release a line
held low by another device.

## Build and upload

The environments use different PlatformIO platforms and frameworks, but their
source filters keep the programs separate. The default environment is the
CH32V003 module, so a plain `pio run` builds only that firmware.

```sh
pio run -e sensor
pio run -e arduino_nano_exemple
pio run -e arduino_nano_version
```

Select the matching board and programmer before uploading:

```sh
pio run -e sensor -t upload
pio run -e arduino_nano_exemple -t upload
pio run -e arduino_nano_version -t upload
pio device monitor -e arduino_nano_version
```

The module configuration uses the board's default WCH-Link upload method.
The Nano configuration targets the classic ATmega328P Nano and uses serial at
115200 baud. Other Nano variants or bootloaders may require a different
PlatformIO board or upload configuration.

### Host regression tests (Windows)

From an MSVC Developer Command Prompt with Python available, run:

```sh
python test\host\test_firmware.py
python test\host\test_library.py
```

The tests compile the production I2C handlers, ADC averaging and library with
register/Wire mocks. They cover version reads, short and overlong reads,
snapshot consistency, normal final NACK, STOP/pointer preservation, invalid
pointers, bus-error recovery, multiple buses and addresses, communication errors
and rejection of invalid scans.
These tests do not emulate electrical timing or replace hardware validation.

WCH references: [CH32V003 documentation](https://github.com/openwch/ch32v003/tree/main/Datasheet),
[I2C interrupt example](https://github.com/openwch/ch32v003/tree/main/EVT/EXAM/I2C/I2C_7bit_Interrupt_Mode),
and [ADC example](https://github.com/openwch/ch32v003/tree/main/EVT/EXAM/ADC/ADC_DMA).


## About PCB 

![schema](images/components_schema.png)

![pcb_down](images/pcb_down.png)

![pcb_up](images/pcb_up.png)


## Example of key 3D printed

![key](images/key.png)

