#include "MagnetKeySensor.h"

MagnetKeySensor::MagnetKeySensor(TwoWire &wire, uint8_t address)
    : wire_(wire), address_(address)
{
}

MagnetKeySensor::Error MagnetKeySensor::readRegister(uint8_t reg, uint8_t *data, uint8_t length)
{
    if (address_ < 0x08 || address_ > 0x77) {
        return Error::InvalidAddress;
    }

    wire_.beginTransmission(address_);
    if (wire_.write(reg) != 1) {
        wire_.endTransmission(true);
        return Error::WriteFailed;
    }
    uint8_t status = wire_.endTransmission(false);
    if (status != 0) {
        switch (status) {
        case 2: return Error::AddressNack;
        case 3: return Error::DataNack;
        case 5: return Error::Timeout;
        default: return Error::TransmissionFailed;
        }
    }

    size_t count = wire_.requestFrom((uint8_t)address_, (uint8_t)length, (uint8_t)true);
    if (count != length) {
        while (wire_.available() > 0) {
            wire_.read();
        }
        return Error::ShortRead;
    }
    for (uint8_t i = 0; i < length; ++i) {
        int value = wire_.read();
        if (value < 0) {
            return Error::ShortRead;
        }
        data[i] = (uint8_t)value;
    }
    return Error::Ok;
}

MagnetKeySensor::Error MagnetKeySensor::readMeasurements(Measurements &measurements)
{
    uint8_t data[SENSOR_COUNT * 2];
    Error error = readRegister(0, data, sizeof(data));
    if (error != Error::Ok) {
        return error;
    }
    Measurements next = {};
    for (uint8_t i = 0; i < SENSOR_COUNT; ++i) {
        next.values[i] = (uint16_t)data[2 * i] | ((uint16_t)data[2 * i + 1] << 8);
        if (next.values[i] > 1023) {
            return Error::InvalidMeasurement;
        }
    }
    measurements = next;
    return Error::Ok;
}

MagnetKeySensor::Error MagnetKeySensor::readFirmwareVersion(uint16_t &version)
{
    uint8_t data[2];
    Error error = readRegister(0x10, data, sizeof(data));
    if (error != Error::Ok) {
        return error;
    }
    version = (uint16_t)data[0] | ((uint16_t)data[1] << 8);
    return Error::Ok;
}
