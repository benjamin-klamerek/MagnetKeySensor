"""Run selected production routines against register/Wire mocks using MSVC."""

from pathlib import Path
import re
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]


def function(source, signature):
    start = source.index(signature)
    opening = source.index("{", start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


MOCKS = r"""
#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>
#define F(value) value

namespace slave {
enum {
    I2C_STAR1_ADDR = 2, I2C_STAR1_BTF = 4, I2C_STAR1_STOPF = 16,
    I2C_STAR1_RXNE = 64, I2C_STAR1_TXE = 128, I2C_STAR1_BERR = 256,
    I2C_STAR1_ARLO = 512, I2C_STAR1_AF = 1024, I2C_STAR1_OVR = 2048,
    I2C_STAR1_PECERR = 4096, I2C_STAR2_TRA = 4, I2C_CTLR1_ACK = 1024,
    I2C_IT_BUF = 1024, I2C_IT_EVT = 512, I2C_IT_ERR = 256,
    DISABLE = 0, ENABLE = 1, Bit_RESET = 0, Bit_SET = 1,
    GPIOD = 0, GPIOA = 1, GPIO_Pin_6 = 64, GPIO_Pin_2 = 4
};
struct Status {
    uint16_t value = 0;
    operator uint16_t() const { return value; }
    void operator=(uint16_t mask) { value &= mask; }
};
struct Peripheral {
    Status STAR1;
    uint16_t STAR2 = 0, CTLR1 = I2C_CTLR1_ACK;
    uint16_t interrupts = I2C_IT_EVT | I2C_IT_ERR;
    uint8_t received = 0;
} peripheral;
Peripheral *I2C1 = &peripheral;
std::vector<uint8_t> sent;
std::vector<uint16_t> adc;
unsigned adc_index = 0, resets = 0;
void I2C_ITConfig(Peripheral *p, uint16_t mask, int enable) {
    if (enable) p->interrupts |= mask;
    else p->interrupts &= ~mask;
}
void I2C_AcknowledgeConfig(Peripheral *p, int enable) {
    if (enable) p->CTLR1 |= I2C_CTLR1_ACK;
    else p->CTLR1 &= ~I2C_CTLR1_ACK;
}
uint8_t I2C_ReceiveData(Peripheral *p) {
    p->STAR1.value &= ~I2C_STAR1_RXNE;
    return p->received;
}
void I2C_SendData(Peripheral *p, uint8_t value) {
    sent.push_back(value);
    p->STAR1.value &= ~(I2C_STAR1_TXE | I2C_STAR1_BTF);
}
void GPIO_WriteBit(int, int, int) {}
void Delay_Us(int) {}
uint16_t adc_conversion() { return adc.at(adc_index++); }
void reset_i2c();
"""

MASTER_MOCKS = r"""
namespace master {
struct Attempt {
    uint8_t error = 0, count = 8;
    bool write_timeout = false, read_timeout = false;
    std::vector<uint8_t> bytes = {8, 2, 7, 2, 14, 2, 9, 2};
};
struct MockWire {
    std::vector<Attempt> attempts;
    unsigned started = 0, current = 0, offset = 0, ended = 0;
    uint8_t expected_pointer = 0, expected_size = 8;
    bool timeout = false;
    void begin() { offset = 0; }
    void end() { ++ended; }
    void setClock(unsigned long frequency) { assert(frequency == 100000); }
    void setWireTimeout(unsigned long duration, bool reset) {
        assert(duration == 25000 && reset);
        timeout = false;
    }
    void clearWireTimeoutFlag() { timeout = false; }
    bool getWireTimeoutFlag() { return timeout; }
    void beginTransmission(uint8_t address) {
        assert(address == 0x12);
        current = started++;
        assert(current < attempts.size());
    }
    void write(uint8_t pointer) { assert(pointer == expected_pointer); }
    uint8_t endTransmission(bool stop) {
        assert(!stop);
        timeout = attempts[current].write_timeout;
        return attempts[current].error;
    }
    uint8_t requestFrom(uint8_t address, uint8_t count, uint8_t stop) {
        assert(address == 0x12 && count == expected_size && stop);
        timeout = attempts[current].read_timeout;
        offset = 0;
        return attempts[current].count;
    }
    int available() { return int(attempts[current].bytes.size() - offset); }
    int read() { return attempts[current].bytes.at(offset++); }
} Wire;
struct MockSerial {
    std::string log;
    void print(const char *text) { log += text; }
    void println(const char *text) { log += text; log += '\n'; }
    void println(uint8_t value) { log += std::to_string(value); log += '\n'; }
} Serial;
void delay(unsigned long duration) { assert(duration == 2); }
#define I2C_ADDRESS 0x12
"""

VERSION_MASTER_MOCKS = r"""
}
namespace version_master {
using master::Attempt;
using master::MockWire;
using master::MockSerial;
MockWire Wire;
MockSerial Serial;
void delay(unsigned long duration) { assert(duration == 2); }
"""

TESTS = r"""
}
namespace slave {
void reset_i2c() {
    ++resets;
    peripheral = Peripheral{};
    register_pointer = transmitting = expecting_pointer = 0;
}
void event(uint16_t flags, bool read = false, uint8_t received = 0) {
    peripheral.STAR1.value = flags;
    peripheral.STAR2 = read ? I2C_STAR2_TRA : 0;
    peripheral.received = received;
    handle_i2c_interrupt();
    assert((peripheral.interrupts & (I2C_IT_EVT | I2C_IT_ERR)) ==
           (I2C_IT_EVT | I2C_IT_ERR));
}
void select(uint8_t pointer) {
    event(I2C_STAR1_ADDR);
    event(I2C_STAR1_RXNE, false, pointer);
}
void test_reads() {
    const uint16_t values[] = {520, 519, 526, 521};
    const std::vector<uint8_t> expected = {8, 2, 7, 2, 14, 2, 9, 2};
    for (int i = 0; i < 4; ++i) measurements[i] = values[i];
    for (int length : {1, 3, 8, 12}) {
        sent.clear();
        select(0);
        event(I2C_STAR1_ADDR | I2C_STAR1_TXE, true);
        assert(sent.size() == 1);
        assert(!(peripheral.interrupts & I2C_IT_BUF));
        event(I2C_STAR1_TXE, true);
        assert(sent.size() == 1); // No speculative preload.
        measurements[0] = 0; // The in-flight snapshot must stay unchanged.
        for (int i = 1; i < length; ++i) event(I2C_STAR1_BTF, true);
        for (int i = 0; i < length; ++i)
            assert(sent[i] == (i < 8 ? expected[i] : 0xff));
        event(I2C_STAR1_AF | I2C_STAR1_TXE, true);
        assert(sent.size() == static_cast<unsigned>(length));
        assert(!transmitting && register_pointer == 0 && resets == 0);
        assert(peripheral.CTLR1 & I2C_CTLR1_ACK);
        event(I2C_STAR1_STOPF);
        measurements[0] = values[0];
    }
    // A STOP after pointer selection must preserve a nonzero offset.
    sent.clear();
    select(6);
    event(I2C_STAR1_STOPF);
    event(I2C_STAR1_ADDR, true);
    event(I2C_STAR1_BTF, true);
    assert((sent == std::vector<uint8_t>{9, 2}));
    event(I2C_STAR1_AF, true);
    // The version register is separate from the eight-byte sensor snapshot.
    sent.clear();
    select(0x10);
    event(I2C_STAR1_ADDR, true);
    event(I2C_STAR1_BTF, true);
    event(I2C_STAR1_BTF, true);
    assert((sent == std::vector<uint8_t>{
        uint8_t(FIRMWARE_VERSION & 0xff), uint8_t(FIRMWARE_VERSION >> 8), 0xff}));
    event(I2C_STAR1_AF, true);
    sent.clear();
    select(0x11);
    event(I2C_STAR1_STOPF);
    event(I2C_STAR1_ADDR, true);
    assert(sent.back() == uint8_t(FIRMWARE_VERSION >> 8));
    event(I2C_STAR1_AF, true);
    // Invalid pointer and a bus fault must not prevent the next valid read.
    select(8);
    assert(!(peripheral.CTLR1 & I2C_CTLR1_ACK));
    event(I2C_STAR1_STOPF);
    assert(peripheral.CTLR1 & I2C_CTLR1_ACK);
    event(I2C_STAR1_BERR | I2C_STAR1_TXE);
    assert(resets == 1 && !transmitting);
    select(0);
    event(I2C_STAR1_ADDR, true);
    assert(sent.back() == expected[0]);
    event(I2C_STAR1_AF, true);
    for (int scan = 0; scan < 1000; ++scan) {
        sent.clear();
        select(0);
        event(I2C_STAR1_ADDR, true);
        for (int byte = 1; byte < 8; ++byte) event(I2C_STAR1_BTF, true);
        event(I2C_STAR1_AF, true);
        event(I2C_STAR1_STOPF);
        assert(sent == expected && resets == 1);
    }
}
void test_adc() {
    adc = {1023, 519, 520, 519, 520, 519, 520, 519, 520};
    adc_index = 0;
    assert(read_sensor(0) == 520 && adc_index == 9);
    adc.assign(9, 1023);
    adc_index = 0;
    assert(read_sensor(3) == 1023);
}
}
namespace master {
void test_retries() {
    Attempt good, nack, short_read, timeout, write_timeout, invalid;
    nack.error = 2;
    short_read.count = 3;
    short_read.bytes.resize(3);
    timeout.read_timeout = true;
    write_timeout.write_timeout = true;
    invalid.bytes[7] = 0xff;
    for (const Attempt &failure : {nack, short_read, timeout, write_timeout, invalid}) {
        Wire = MockWire{};
        Serial.log.clear();
        Wire.attempts = {failure, good};
        uint16_t values[4] = {99, 99, 99, 99};
        assert(readMeasurements(values));
        assert(values[0] == 520 && values[1] == 519 &&
               values[2] == 526 && values[3] == 521);
        assert(Wire.started == 2 && Wire.ended == 1);
        assert(Serial.log.find("recovered") != std::string::npos);
    }
    Wire = MockWire{};
    Serial.log.clear();
    Wire.attempts = {invalid, invalid, invalid};
    uint16_t values[4] = {99, 99, 99, 99};
    assert(!readMeasurements(values));
    for (uint16_t value : values) assert(value == 99);
    assert(Wire.started == 3 && Wire.ended == 3);
    assert(Serial.log.find("failed after 3 attempts") != std::string::npos);
}
}
namespace version_master {
void test_version() {
    Attempt good, nack, short_read, timeout, write_timeout;
    good.count = 2;
    good.bytes = {0x34, 0x12};
    nack.error = 2;
    short_read.count = 1;
    short_read.bytes = {0x34};
    timeout.read_timeout = true;
    write_timeout.write_timeout = true;
    for (const Attempt &failure : {nack, short_read, timeout, write_timeout}) {
        Wire = MockWire{};
        Wire.expected_pointer = 0x10;
        Wire.expected_size = 2;
        Serial.log.clear();
        Wire.attempts = {failure, good};
        uint16_t version = 0;
        assert(readVersion(version));
        assert(version == 0x1234 && Wire.started == 2 && Wire.ended == 1);
        assert(Serial.log.find("recovered") != std::string::npos);
    }
    Wire = MockWire{};
    Wire.expected_pointer = 0x10;
    Wire.expected_size = 2;
    Serial.log.clear();
    Wire.attempts = {nack, nack, nack};
    uint16_t version = 99;
    assert(!readVersion(version));
    assert(version == 99 && Wire.started == 3 && Wire.ended == 3);
    assert(Serial.log.find("failed after 3 attempts") != std::string::npos);
}
}
int main() {
    slave::test_reads();
    slave::test_adc();
    master::test_retries();
    version_master::test_version();
    std::cout << "PASS: slave transactions, ADC averaging, Nano reads\n";
}
"""


def main():
    if not shutil.which("cl"):
        raise SystemExit("Run from an MSVC Developer Command Prompt (cl required).")
    slave = (ROOT / "src" / "sensor.c").read_text()
    master = (ROOT / "src" / "nano" / "nano_example.cpp").read_text()
    version_master = (ROOT / "src" / "nano" / "nano_version.cpp").read_text()
    source = MOCKS + slave[slave.index("#define SENSOR_COUNT"):slave.index("void NMI_Handler")]
    for signature in (
        "static uint16_t read_sensor",
        "static void finish_i2c_transaction",
        "static void send_i2c_byte",
        "static void handle_i2c_interrupt",
    ):
        source += "\n" + function(slave, signature)
    source += "\n}\n#undef SENSOR_COUNT\n#undef REGISTER_SIZE\n#undef VERSION_REGISTER\n"
    source += MASTER_MOCKS + master[master.index("static const uint8_t SENSOR_COUNT"):master.index("void setup")]
    source += VERSION_MASTER_MOCKS + version_master[version_master.index("static const uint8_t VERSION_REGISTER"):version_master.index("void setup")]
    source += TESTS
    with tempfile.TemporaryDirectory(prefix="magnetkey-tests-") as folder:
        path = Path(folder)
        multi_byte_source, replacements = re.subn(
            r"(?m)^#define FIRMWARE_VERSION \d+$",
            "#define FIRMWARE_VERSION 4660",
            source,
        )
        if replacements != 1:
            raise SystemExit("Expected one integer FIRMWARE_VERSION definition.")
        for variant in (source, multi_byte_source):
            (path / "tests.cpp").write_text(variant)
            subprocess.run(
                ["cl", "/nologo", "/EHsc", "/W4", "/WX", "tests.cpp", "/Fe:tests.exe"],
                cwd=path, check=True,
            )
            subprocess.run([str(path / "tests.exe")], cwd=path, check=True)


if __name__ == "__main__":
    main()
