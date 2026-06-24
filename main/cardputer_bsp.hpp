#pragma once

#include <cstddef>
#include <cstdint>

#include "esp_lcd_panel_ops.h"
#include "freertos/FreeRTOS.h"

namespace board {

class CardputerBsp {
public:
    static constexpr int kDisplayWidth = 240;
    static constexpr int kDisplayHeight = 135;

    void initializeDisplay();
    void initializeKeyboard();
    void initializeMidiUart();
    void presentFrame(const uint16_t *framebuffer);
    uint64_t scanKeyboardState();
    void writeMidi(const uint8_t *data, std::size_t len);
    int readMidiByte(uint8_t *byte, TickType_t timeout);

private:
    void setKeyboardRow(uint8_t row);

    esp_lcd_panel_handle_t panel_ = nullptr;
};

} // namespace board
