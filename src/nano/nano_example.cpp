#include <Arduino.h>
#include <Wire.h>
#include <MagnetKeySensor.h>

#ifndef I2C_ADDRESS
#error "Define the 7-bit I2C_ADDRESS in platformio.ini"
#endif

MagnetKeySensor sensor(Wire, I2C_ADDRESS);

void setup()
{
    Serial.begin(115200);
    Wire.begin();
    Wire.setClock(100000);
    Wire.setWireTimeout(25000, false);
    delay(10);
}

void loop()
{
    MagnetKeySensor::Measurements measurements;
    MagnetKeySensor::Error error = MagnetKeySensor::Error::Ok;
    for (uint8_t attempt = 0; attempt < 3; ++attempt) {
        error = sensor.readMeasurements(measurements);
        if (error == MagnetKeySensor::Error::Ok) {
            if (attempt != 0) {
                Serial.println(F("I2C communication recovered"));
            }
            break;
        }
        Serial.print(F("I2C read error: "));
        Serial.println((uint8_t)error);
        if (attempt < 2) {
            delay(2);
        }
    }
    if (error == MagnetKeySensor::Error::Ok) {
        for (uint8_t i = 0; i < MagnetKeySensor::SENSOR_COUNT; ++i) {
            Serial.print(F("Sensor "));
            Serial.print(i + 1);
            Serial.print(F(": "));
            Serial.print(measurements.values[i]);
            Serial.print(i == MagnetKeySensor::SENSOR_COUNT - 1 ? '\n' : '\t');
        }
    } else {
        Serial.println(F("I2C read failed after 3 attempts; check slave, wiring and pull-ups"));
    }
    delay(1000);
}
