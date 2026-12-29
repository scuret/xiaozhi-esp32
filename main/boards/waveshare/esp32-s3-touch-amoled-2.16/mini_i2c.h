// Mini Taco: a chip on the shared I2C bus that is allowed to be missing or to stop answering.
// The stock I2cDevice restarts the Mini on any error; this one reports it, so a toy feature can never do that.
#ifndef MINI_I2C_H
#define MINI_I2C_H

#include <cstdint>
#include <cstring>

#include <driver/i2c_master.h>

class MiniI2c {
public:
    // False when no chip answers at this address.
    bool Begin(i2c_master_bus_handle_t bus, uint8_t addr) {
        if (i2c_master_probe(bus, addr, kTimeoutMs) != ESP_OK) {
            return false;
        }
        i2c_device_config_t cfg = {};
        cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        cfg.device_address = addr;
        cfg.scl_speed_hz = 400 * 1000;
        return i2c_master_bus_add_device(bus, &cfg, &dev_) == ESP_OK;
    }
    bool Read(uint8_t reg, uint8_t* out, size_t n) {
        return dev_ != nullptr && i2c_master_transmit_receive(dev_, &reg, 1, out, n, kTimeoutMs) == ESP_OK;
    }
    bool Write(uint8_t reg, const uint8_t* data, size_t n) {
        uint8_t tx[9];
        if (dev_ == nullptr || n > sizeof(tx) - 1) {
            return false;
        }
        tx[0] = reg;
        memcpy(tx + 1, data, n);
        return i2c_master_transmit(dev_, tx, n + 1, kTimeoutMs) == ESP_OK;
    }
    bool Write(uint8_t reg, uint8_t value) { return Write(reg, &value, 1); }

private:
    static constexpr int kTimeoutMs = 20;
    i2c_master_dev_handle_t dev_ = nullptr;
};

#endif
