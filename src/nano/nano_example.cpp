#include <Arduino.h>
#include <Wire.h>

#ifndef I2C_ADDRESS
#error "Define the 7-bit I2C_ADDRESS in platformio.ini"
#elif I2C_ADDRESS < 0x08 || I2C_ADDRESS > 0x77
#error "I2C_ADDRESS must be a 7-bit address from 0x08 to 0x77"
#endif

static const uint8_t SENSOR_COUNT = 4;
static const uint8_t REGISTER_SIZE = SENSOR_COUNT * 2;
static const uint8_t READ_ATTEMPTS = 3;

static void initWire()
{
    Wire.begin();
    Wire.setClock(100000);
    Wire.setWireTimeout(25000, true);
}

static bool readMeasurementsOnce(uint16_t measurements[SENSOR_COUNT])
{
    Wire.clearWireTimeoutFlag();
    Wire.beginTransmission(I2C_ADDRESS);
    Wire.write((uint8_t)0);
    uint8_t error = Wire.endTransmission(false);
    if (Wire.getWireTimeoutFlag()) {
        Serial.println(F("I2C register write timed out"));
        return false;
    }
    if (error != 0) {
        Serial.print(F("I2C register write failed: "));
        Serial.println(error);
        if (error == 2) {
            Serial.println(F("Slave address not acknowledged"));
        }
        return false;
    }

    uint8_t count = Wire.requestFrom((uint8_t)I2C_ADDRESS, REGISTER_SIZE, (uint8_t)true);
    if (Wire.getWireTimeoutFlag()) {
        Serial.println(F("I2C read timed out"));
        return false;
    }
    if (count != REGISTER_SIZE || Wire.available() != REGISTER_SIZE) {
        Serial.print(F("Incomplete I2C read, bytes received: "));
        Serial.println(count);
        return false;
    }

    uint16_t next[SENSOR_COUNT];
    for (uint8_t i = 0; i < SENSOR_COUNT; ++i) {
        int low = Wire.read();
        int high = Wire.read();
        if (low < 0 || high < 0) {
            Serial.println(F("Missing I2C data byte"));
            return false;
        }
        next[i] = (uint16_t)((uint16_t)low | ((uint16_t)high << 8));
        if (next[i] > 1023) {
            Serial.println(F("Invalid I2C ADC value"));
            return false;
        }
    }
    for (uint8_t i = 0; i < SENSOR_COUNT; ++i) {
        measurements[i] = next[i];
    }
    return true;
}

static bool readMeasurements(uint16_t measurements[SENSOR_COUNT])
{
    for (uint8_t attempt = 0; attempt < READ_ATTEMPTS; ++attempt) {
        if (readMeasurementsOnce(measurements)) {
            if (attempt != 0) {
                Serial.println(F("I2C communication recovered"));
            }
            return true;
        }
        Wire.end();
        initWire();
        if (attempt + 1 < READ_ATTEMPTS) {
            delay(2);
        }
    }
    Serial.println(F("I2C read failed after 3 attempts; check slave, wiring and pull-ups"));
    return false;
}

void setup()
{
    Serial.begin(115200);
    initWire();
    delay(10);
}

void loop()
{
    uint16_t measurements[SENSOR_COUNT];
    if (readMeasurements(measurements)) {
        for (uint8_t i = 0; i < SENSOR_COUNT; ++i) {
            Serial.print(F("Sensor "));
            Serial.print(i + 1);
            Serial.print(F(": "));
            Serial.print(measurements[i]);
            Serial.print(i == SENSOR_COUNT - 1 ? '\n' : '\t');
        }
    }
    delay(1000);
}
