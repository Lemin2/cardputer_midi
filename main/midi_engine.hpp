#pragma once

#include <array>
#include <cstdint>

#include "freertos/FreeRTOS.h"

#include "midi_types.hpp"

namespace midi {

enum class ChannelEffect : uint8_t {
    Reverb,
    Chorus,
    Vibrato,
};

class MidiEngine {
public:
    explicit MidiEngine(MidiOutputSink &output);

    void initialize();
    void setUsbMounted(bool mounted);
    MidiSnapshot snapshot() const;
    void syncAllChannels();

    uint8_t selectedChannel() const;
    uint8_t keyboardNoteOn(uint8_t note);
    void keyboardNoteOff(uint8_t channel, uint8_t note);

    void cycleViewPage(int delta);
    void selectChannelDelta(int delta);
    void adjustMasterVolume(int delta);
    void adjustChannelVolume(int delta);
    void adjustChannelExpression(int delta);
    void adjustChannelProgram(int delta);
    void adjustPitchBend(int delta);
    void adjustCustomCcNumber(int delta);
    void adjustCustomCcValue(int delta);
    void allNotesOffSelected();
    void adjustChannelPan(int delta);
    void adjustChannelEffect(ChannelEffect effect, int delta);
    void toggleMuteSelected();
    void toggleSoloSelected();
    void toggleSustainSelected();
    void refreshSelectedChannelState();
    void adjustTranspose(int delta);
    void adjustOctave(int delta);
    void adjustVelocity(int delta);
    void panicAll();

    void processUsbPacket(const uint8_t packet[4]);
    void processPortaByte(uint8_t byte);

private:
    struct PortaParserState {
        std::array<uint8_t, 3> msg{};
        uint8_t running_status = 0;
        int expected_data_len = 0;
        int data_pos = 0;
    };

    static uint8_t clampU8(int value);
    bool channelAudible(uint8_t ch) const;
    void recordTxNote(uint8_t note);
    void recordRxNote(uint8_t note);
    void writeUsb(const uint8_t *data, std::size_t len);
    void writePortA(const uint8_t *data, std::size_t len);
    void writeBoth(const uint8_t *data, std::size_t len);
    void sendCc(uint8_t channel, uint8_t cc, uint8_t value);
    void sendProgram(uint8_t channel, uint8_t program);
    void sendNote(uint8_t channel, uint8_t note, uint8_t velocity, bool on);
    void sendPitchBend(uint8_t channel, int16_t bend);
    void noteAllNotesOff(uint8_t channel);
    void sendChannelState(uint8_t channel);
    bool midiChannelNoteAllowed(uint8_t status, uint8_t velocity) const;
    void applyInboundChannelState(uint8_t status, uint8_t data1, uint8_t data2);
    static std::size_t usbMidiPacketDataLen(uint8_t cin);
    static int midiStatusDataLen(uint8_t status);

    MidiOutputSink &output_;
    std::array<MidiChannelState, kChannelCount> channels_{};
    MidiUiState ui_{};
    MidiStatus status_{};
    mutable portMUX_TYPE status_mux_ = portMUX_INITIALIZER_UNLOCKED;
    PortaParserState porta_parser_{};
};

} // namespace midi
