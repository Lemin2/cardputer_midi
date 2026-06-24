#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace midi {

constexpr std::size_t kChannelCount = 16;
constexpr uint8_t kInvalidNote = 0xFF;
constexpr uint8_t kNoteOff = 0x80;
constexpr uint8_t kNoteOn = 0x90;

struct MidiStatus {
    bool usb_mounted = false;
    uint32_t tx_count = 0;
    uint32_t rx_count = 0;
    uint8_t last_tx_note = kInvalidNote;
    uint8_t last_rx_note = kInvalidNote;
};

struct MidiChannelState {
    uint8_t program = 0;
    uint8_t volume = 100;
    uint8_t expression = 127;
    uint8_t pan = 64;
    uint8_t reverb = 32;
    uint8_t chorus = 0;
    uint8_t vibrato = 0;
    uint8_t sustain = 0;
    bool mute = false;
    bool solo = false;
    uint8_t active_notes = 0;
    int16_t pitch_bend = 0;
};

struct MidiUiState {
    uint8_t master_volume = 100;
    int8_t transpose = 0;
    int8_t octave = 0;
    uint8_t velocity = 100;
    uint8_t selected_channel = 0;
    uint8_t view_page = 0;
    uint8_t custom_cc_num = 74;
    uint8_t custom_cc_value = 64;
};

struct MidiSnapshot {
    MidiStatus status{};
    MidiUiState ui{};
    std::array<MidiChannelState, kChannelCount> channels{};
};

class MidiOutputSink {
public:
    virtual void writeUsb(const uint8_t *data, std::size_t len) = 0;
    virtual void writePortA(const uint8_t *data, std::size_t len) = 0;

protected:
    ~MidiOutputSink() = default;
};

} // namespace midi
