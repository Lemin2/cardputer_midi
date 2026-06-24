#pragma once

#include <cstddef>
#include <cstdint>

namespace usb {

class UsbMidiDevice {
public:
    void initialize();
    bool mounted() const;
    bool available() const;
    bool readPacket(uint8_t packet[4]) const;
    void write(const uint8_t *data, std::size_t len) const;
};

} // namespace usb
