#ifndef MOCK_WIRE_H
#define MOCK_WIRE_H

#include <cstddef>
#include <cstdint>
#include <vector>

class TwoWire {
public:
    uint8_t address = 0, reg = 0, status = 0;
    uint8_t requested = 0;
    bool write_ok = true, stopped = false, write_stopped = false;
    unsigned transmissions = 0, requests = 0;
    size_t count = 0, offset = 0;
    std::vector<uint8_t> bytes;

    void beginTransmission(uint8_t value) { address = value; ++transmissions; }
    size_t write(uint8_t value) { reg = value; return write_ok ? 1 : 0; }
    uint8_t endTransmission(bool stop) {
        write_stopped = stop;
        stopped = stop;
        return status;
    }
    size_t requestFrom(uint8_t value, uint8_t length, uint8_t stop) {
        address = value;
        requested = length;
        stopped = stop != 0;
        ++requests;
        offset = 0;
        return count;
    }
    int available() { return static_cast<int>(bytes.size() - offset); }
    int read() { return offset < bytes.size() ? bytes[offset++] : -1; }
};

extern TwoWire Wire;

#endif
