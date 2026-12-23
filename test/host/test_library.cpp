#include <cassert>
#include "MagnetKeySensor.h"

TwoWire Wire;
using Error = MagnetKeySensor::Error;

int main()
{
    TwoWire bus;
    MagnetKeySensor first(bus, 0x12), second(bus, 0x13);
    MagnetKeySensor::Measurements measurements = {{99, 99, 99, 99}};
    bus.bytes = {0, 0, 0xff, 3, 8, 2, 9, 2};
    bus.count = 8;
    assert(first.readMeasurements(measurements) == Error::Ok);
    assert(bus.address == 0x12 && bus.reg == 0 && bus.requested == 8 && bus.stopped);
    assert(!bus.write_stopped);
    assert(measurements.values[0] == 0 && measurements.values[1] == 1023);
    assert(measurements.values[2] == 520 && measurements.values[3] == 521);

    bus.bytes = {0x34, 0x12};
    bus.count = 2;
    uint16_t version = 99;
    assert(second.readFirmwareVersion(version) == Error::Ok && version == 0x1234);
    assert(bus.address == 0x13 && bus.reg == 0x10 && bus.requested == 2 && bus.stopped);

    TwoWire other;
    other.bytes = {0xff, 0xff};
    other.count = 2;
    MagnetKeySensor third(other, 0x77);
    assert(third.readFirmwareVersion(version) == Error::Ok && version == 65535);
    assert(other.address == 0x77 && bus.address == 0x13);

    MagnetKeySensor invalid(bus, 0x07);
    unsigned previous = bus.transmissions;
    assert(invalid.readFirmwareVersion(version) == Error::InvalidAddress);
    assert(bus.transmissions == previous && version == 65535);
    MagnetKeySensor invalid_high(bus, 0x78);
    assert(invalid_high.readFirmwareVersion(version) == Error::InvalidAddress);

    bus.write_ok = false;
    assert(first.readFirmwareVersion(version) == Error::WriteFailed && bus.stopped);
    bus.write_ok = true;
    for (uint8_t status : {uint8_t(1), uint8_t(2), uint8_t(3), uint8_t(4), uint8_t(5)}) {
        bus.status = status;
        Error expected = status == 2 ? Error::AddressNack :
                         status == 3 ? Error::DataNack :
                         status == 5 ? Error::Timeout : Error::TransmissionFailed;
        unsigned requests = bus.requests;
        assert(first.readFirmwareVersion(version) == expected);
        assert(bus.requests == requests && version == 65535);
    }
    bus.status = 0;
    bus.count = 1;
    bus.bytes = {0x34};
    assert(first.readFirmwareVersion(version) == Error::ShortRead);
    assert(version == 65535 && bus.available() == 0);
    bus.count = 2;
    assert(first.readFirmwareVersion(version) == Error::ShortRead && version == 65535);

    bus.count = 8;
    bus.bytes = {0, 0, 0xff, 3, 0, 0, 0, 4};
    measurements = {{99, 99, 99, 99}};
    assert(first.readMeasurements(measurements) == Error::InvalidMeasurement);
    for (uint16_t value : measurements.values) assert(value == 99);

    bus.bytes = {8, 2, 7, 2, 14, 2, 9, 2};
    assert(first.readMeasurements(measurements) == Error::Ok);
    assert(measurements.values[0] == 520);

    Wire.bytes = {1, 0};
    Wire.count = 2;
    MagnetKeySensor default_sensor;
    assert(default_sensor.readFirmwareVersion(version) == Error::Ok);
    assert(Wire.address == 0x12 && version == 1);
}
