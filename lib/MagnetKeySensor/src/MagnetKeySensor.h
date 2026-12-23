#ifndef MAGNET_KEY_SENSOR_H
#define MAGNET_KEY_SENSOR_H

#include <Wire.h>

class MagnetKeySensor {
public:
    static const uint8_t SENSOR_COUNT = 4;
    static const uint8_t DEFAULT_ADDRESS = 0x12;

    struct Measurements {
        uint16_t values[SENSOR_COUNT];
    };

    enum class Error : uint8_t {
        Ok,
        InvalidAddress,
        WriteFailed,
        AddressNack,
        DataNack,
        Timeout,
        TransmissionFailed,
        ShortRead,
        InvalidMeasurement
    };

    explicit MagnetKeySensor(TwoWire &wire = Wire, uint8_t address = DEFAULT_ADDRESS);

    Error readMeasurements(Measurements &measurements);
    Error readFirmwareVersion(uint16_t &version);

private:
    Error readRegister(uint8_t reg, uint8_t *data, uint8_t length);

    TwoWire &wire_;
    uint8_t address_;
};

#endif
