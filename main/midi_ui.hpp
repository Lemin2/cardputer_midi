#pragma once

#include <array>
#include <cstdint>

#include "cardputer_bsp.hpp"
#include "midi_engine.hpp"
#include "midi_types.hpp"

namespace ui {

class MidiUi {
public:
    struct KeyLabel {
        const char *base;
        const char *shifted;
    };

    static constexpr int kKeyRowCount = 4;
    static constexpr int kKeyColCount = 14;
    static constexpr int kKeyCount = kKeyRowCount * kKeyColCount;

    explicit MidiUi(midi::MidiEngine &engine);

    void handleKeyboardState(uint64_t pressed_mask);
    void render(const midi::MidiSnapshot &snapshot);
    const uint16_t *framebuffer() const;

private:
    static constexpr int kFnRow = 2;
    static constexpr int kFnCol = 0;
    static constexpr int kShiftRow = 2;
    static constexpr int kShiftCol = 1;

    static int keyIndex(int row, int col);
    static const KeyLabel &keyAt(int row, int col);
    static bool keyIsDown(uint64_t mask, int row, int col);
    static bool keyIs(const KeyLabel &key, const char *name);
    static bool keyIsLetterLabel(const char *label);
    int noteForKey(int row, int col, bool shift_held) const;
    void handlePlayPress(int row, int col, bool shift_held);
    void handlePlayRelease(int row, int col);
    void handleControlPress(int row, int col);
    void clear(uint16_t color);
    void drawChar(int x, int y, char c, uint16_t color, uint8_t scale);
    void drawText(int x, int y, const char *text, uint16_t color, uint8_t scale);
    static const uint8_t *glyphForChar(char c);

    midi::MidiEngine &engine_;
    std::array<uint16_t, board::CardputerBsp::kDisplayWidth * board::CardputerBsp::kDisplayHeight> framebuffer_{};
    std::array<uint8_t, kKeyCount> key_notes_{};
    std::array<uint8_t, kKeyCount> key_channels_{};
    uint64_t previous_key_mask_ = 0;
};

} // namespace ui
