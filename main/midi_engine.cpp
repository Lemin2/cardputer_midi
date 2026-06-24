#include "midi_engine.hpp"

#include <cstring>

namespace midi {

MidiEngine::MidiEngine(MidiOutputSink &output) : output_(output)
{
}

void MidiEngine::initialize()
{
    channels_.fill(MidiChannelState{});
    ui_ = MidiUiState{};
    status_ = MidiStatus{};
    porta_parser_ = PortaParserState{};
}

void MidiEngine::setUsbMounted(bool mounted)
{
    taskENTER_CRITICAL(&status_mux_);
    status_.usb_mounted = mounted;
    taskEXIT_CRITICAL(&status_mux_);
}

MidiSnapshot MidiEngine::snapshot() const
{
    MidiSnapshot copy;
    copy.channels = channels_;
    copy.ui = ui_;
    taskENTER_CRITICAL(&status_mux_);
    copy.status = status_;
    taskEXIT_CRITICAL(&status_mux_);
    return copy;
}

void MidiEngine::syncAllChannels()
{
    for (uint8_t ch = 0; ch < kChannelCount; ++ch) {
        sendChannelState(ch);
    }
}

uint8_t MidiEngine::selectedChannel() const
{
    return ui_.selected_channel;
}

uint8_t MidiEngine::keyboardNoteOn(uint8_t note)
{
    const uint8_t channel = ui_.selected_channel;
    if (!channelAudible(channel)) {
        return kInvalidNote;
    }

    const uint8_t velocity = clampU8(static_cast<int>(ui_.velocity) * ui_.master_volume / 127);
    sendNote(channel, note, velocity, true);
    if (channels_[channel].active_notes < 0xFF) {
        ++channels_[channel].active_notes;
    }
    recordTxNote(note);
    return channel;
}

void MidiEngine::keyboardNoteOff(uint8_t channel, uint8_t note)
{
    if (channel >= kChannelCount) {
        return;
    }

    sendNote(channel, note, 0, false);
    if (channels_[channel].active_notes > 0) {
        --channels_[channel].active_notes;
    }
}

void MidiEngine::cycleViewPage(int delta)
{
    const int page = (static_cast<int>(ui_.view_page) + delta + 4) % 4;
    ui_.view_page = static_cast<uint8_t>(page);
}

void MidiEngine::selectChannelDelta(int delta)
{
    const int channel = (static_cast<int>(ui_.selected_channel) + delta + 16) % 16;
    ui_.selected_channel = static_cast<uint8_t>(channel);
    sendChannelState(ui_.selected_channel);
}

void MidiEngine::adjustMasterVolume(int delta)
{
    ui_.master_volume = clampU8(static_cast<int>(ui_.master_volume) + delta);
    for (uint8_t ch = 0; ch < kChannelCount; ++ch) {
        sendChannelState(ch);
    }
}

void MidiEngine::adjustChannelVolume(int delta)
{
    const uint8_t ch = ui_.selected_channel;
    channels_[ch].volume = clampU8(static_cast<int>(channels_[ch].volume) + delta);
    sendCc(ch, 7, channels_[ch].volume);
}

void MidiEngine::adjustChannelExpression(int delta)
{
    const uint8_t ch = ui_.selected_channel;
    channels_[ch].expression = clampU8(static_cast<int>(channels_[ch].expression) + delta);
    sendChannelState(ch);
}

void MidiEngine::adjustChannelProgram(int delta)
{
    const uint8_t ch = ui_.selected_channel;
    channels_[ch].program = clampU8(static_cast<int>(channels_[ch].program) + delta);
    sendProgram(ch, channels_[ch].program);
}

void MidiEngine::adjustPitchBend(int delta)
{
    const uint8_t ch = ui_.selected_channel;
    int bend = static_cast<int>(channels_[ch].pitch_bend) + delta;
    if (bend < -8192) {
        bend = -8192;
    } else if (bend > 8191) {
        bend = 8191;
    }
    channels_[ch].pitch_bend = static_cast<int16_t>(bend);
    sendPitchBend(ch, channels_[ch].pitch_bend);
}

void MidiEngine::adjustCustomCcNumber(int delta)
{
    ui_.custom_cc_num = clampU8(static_cast<int>(ui_.custom_cc_num) + delta);
}

void MidiEngine::adjustCustomCcValue(int delta)
{
    ui_.custom_cc_value = clampU8(static_cast<int>(ui_.custom_cc_value) + delta);
    sendCc(ui_.selected_channel, ui_.custom_cc_num, ui_.custom_cc_value);
}

void MidiEngine::allNotesOffSelected()
{
    const uint8_t ch = ui_.selected_channel;
    noteAllNotesOff(ch);
    channels_[ch].active_notes = 0;
}

void MidiEngine::adjustChannelPan(int delta)
{
    const uint8_t ch = ui_.selected_channel;
    channels_[ch].pan = clampU8(static_cast<int>(channels_[ch].pan) + delta);
    sendCc(ch, 10, channels_[ch].pan);
}

void MidiEngine::adjustChannelEffect(ChannelEffect effect, int delta)
{
    const uint8_t ch = ui_.selected_channel;
    uint8_t cc = 0;
    uint8_t *field = nullptr;

    switch (effect) {
    case ChannelEffect::Reverb:
        cc = 91;
        field = &channels_[ch].reverb;
        break;
    case ChannelEffect::Chorus:
        cc = 93;
        field = &channels_[ch].chorus;
        break;
    case ChannelEffect::Vibrato:
        cc = 1;
        field = &channels_[ch].vibrato;
        break;
    }

    *field = clampU8(static_cast<int>(*field) + delta);
    sendCc(ch, cc, *field);
}

void MidiEngine::toggleMuteSelected()
{
    const uint8_t ch = ui_.selected_channel;
    channels_[ch].mute = !channels_[ch].mute;
    if (channels_[ch].mute) {
        noteAllNotesOff(ch);
        channels_[ch].active_notes = 0;
    }
}

void MidiEngine::toggleSoloSelected()
{
    const uint8_t ch = ui_.selected_channel;
    channels_[ch].solo = !channels_[ch].solo;
    if (!channels_[ch].solo) {
        return;
    }

    for (uint8_t i = 0; i < kChannelCount; ++i) {
        if (i == ch) {
            continue;
        }
        noteAllNotesOff(i);
        channels_[i].active_notes = 0;
    }
}

void MidiEngine::toggleSustainSelected()
{
    const uint8_t ch = ui_.selected_channel;
    channels_[ch].sustain = channels_[ch].sustain ? 0 : 127;
    sendCc(ch, 64, channels_[ch].sustain);
}

void MidiEngine::refreshSelectedChannelState()
{
    sendChannelState(ui_.selected_channel);
}

void MidiEngine::adjustTranspose(int delta)
{
    ui_.transpose = static_cast<int8_t>(ui_.transpose + delta);
}

void MidiEngine::adjustOctave(int delta)
{
    ui_.octave = static_cast<int8_t>(ui_.octave + delta);
}

void MidiEngine::adjustVelocity(int delta)
{
    ui_.velocity = clampU8(static_cast<int>(ui_.velocity) + delta);
}

void MidiEngine::panicAll()
{
    for (uint8_t ch = 0; ch < kChannelCount; ++ch) {
        channels_[ch].active_notes = 0;
        noteAllNotesOff(ch);
    }
}

void MidiEngine::processUsbPacket(const uint8_t packet[4])
{
    const std::size_t payload_len = usbMidiPacketDataLen(packet[0]);
    const uint8_t status = packet[1];
    if (!midiChannelNoteAllowed(status, packet[3])) {
        return;
    }

    applyInboundChannelState(status, packet[2], packet[3]);
    writePortA(&packet[1], payload_len);
    if ((status & 0xF0) == kNoteOn && packet[3] > 0) {
        recordRxNote(packet[2]);
    }
}

void MidiEngine::processPortaByte(uint8_t byte)
{
    if (byte >= 0xF8) {
        writeUsb(&byte, 1);
        return;
    }

    if ((byte & 0x80U) != 0U) {
        porta_parser_.running_status = byte;
        porta_parser_.expected_data_len = midiStatusDataLen(byte);
        porta_parser_.data_pos = 0;
        porta_parser_.msg[0] = byte;
        if (porta_parser_.expected_data_len == 0) {
            writeUsb(&byte, 1);
            porta_parser_ = PortaParserState{};
        }
        return;
    }

    if (porta_parser_.running_status == 0 || porta_parser_.expected_data_len <= 0) {
        return;
    }

    porta_parser_.msg[1 + porta_parser_.data_pos] = byte;
    ++porta_parser_.data_pos;

    if (porta_parser_.data_pos < porta_parser_.expected_data_len) {
        return;
    }

    const std::size_t msg_len = static_cast<std::size_t>(1 + porta_parser_.expected_data_len);
    if (midiChannelNoteAllowed(porta_parser_.msg[0], msg_len > 2 ? porta_parser_.msg[2] : 0)) {
        applyInboundChannelState(porta_parser_.msg[0], porta_parser_.msg[1], msg_len > 2 ? porta_parser_.msg[2] : 0);
        writeUsb(porta_parser_.msg.data(), msg_len);
        if ((porta_parser_.msg[0] & 0xF0) == kNoteOn && porta_parser_.expected_data_len >= 2 && porta_parser_.msg[2] > 0) {
            recordTxNote(porta_parser_.msg[1]);
        }
    }

    porta_parser_.data_pos = 0;
    if (porta_parser_.running_status >= 0xF0) {
        porta_parser_.running_status = 0;
        porta_parser_.expected_data_len = 0;
    }
    porta_parser_.msg[0] = porta_parser_.running_status;
}

uint8_t MidiEngine::clampU8(int value)
{
    if (value < 0) {
        return 0;
    }
    if (value > 127) {
        return 127;
    }
    return static_cast<uint8_t>(value);
}

bool MidiEngine::channelAudible(uint8_t ch) const
{
    bool solo_seen = false;
    for (const MidiChannelState &state : channels_) {
        if (state.solo) {
            solo_seen = true;
            break;
        }
    }

    if (solo_seen) {
        return channels_[ch].solo;
    }
    return !channels_[ch].mute;
}

void MidiEngine::recordTxNote(uint8_t note)
{
    taskENTER_CRITICAL(&status_mux_);
    ++status_.tx_count;
    status_.last_tx_note = note;
    taskEXIT_CRITICAL(&status_mux_);
}

void MidiEngine::recordRxNote(uint8_t note)
{
    taskENTER_CRITICAL(&status_mux_);
    ++status_.rx_count;
    status_.last_rx_note = note;
    taskEXIT_CRITICAL(&status_mux_);
}

void MidiEngine::writeUsb(const uint8_t *data, std::size_t len)
{
    output_.writeUsb(data, len);
}

void MidiEngine::writePortA(const uint8_t *data, std::size_t len)
{
    output_.writePortA(data, len);
}

void MidiEngine::writeBoth(const uint8_t *data, std::size_t len)
{
    writePortA(data, len);
    writeUsb(data, len);
}

void MidiEngine::sendCc(uint8_t channel, uint8_t cc, uint8_t value)
{
    const uint8_t msg[3] = {static_cast<uint8_t>(0xB0 | (channel & 0x0F)), cc, value};
    writeBoth(msg, sizeof(msg));
}

void MidiEngine::sendProgram(uint8_t channel, uint8_t program)
{
    const uint8_t msg[2] = {static_cast<uint8_t>(0xC0 | (channel & 0x0F)), program};
    writeBoth(msg, sizeof(msg));
}

void MidiEngine::sendNote(uint8_t channel, uint8_t note, uint8_t velocity, bool on)
{
    const uint8_t msg[3] = {
        static_cast<uint8_t>((on ? kNoteOn : kNoteOff) | (channel & 0x0F)),
        note,
        static_cast<uint8_t>(on ? velocity : 0),
    };
    writeBoth(msg, sizeof(msg));
}

void MidiEngine::sendPitchBend(uint8_t channel, int16_t bend)
{
    const int32_t centered = 8192 + static_cast<int32_t>(bend);
    const uint16_t value = static_cast<uint16_t>(centered < 0 ? 0 : (centered > 16383 ? 16383 : centered));
    const uint8_t msg[3] = {
        static_cast<uint8_t>(0xE0 | (channel & 0x0F)),
        static_cast<uint8_t>(value & 0x7F),
        static_cast<uint8_t>((value >> 7) & 0x7F),
    };
    writeBoth(msg, sizeof(msg));
}

void MidiEngine::noteAllNotesOff(uint8_t channel)
{
    sendCc(channel, 123, 0);
    sendCc(channel, 120, 0);
}

void MidiEngine::sendChannelState(uint8_t channel)
{
    const MidiChannelState &state = channels_[channel];
    sendProgram(channel, state.program);
    sendCc(channel, 7, state.volume);
    sendCc(channel, 11, clampU8(static_cast<int>(state.expression) * ui_.master_volume / 127));
    sendCc(channel, 10, state.pan);
    sendCc(channel, 91, state.reverb);
    sendCc(channel, 93, state.chorus);
    sendCc(channel, 1, state.vibrato);
    sendCc(channel, 64, state.sustain);
    sendPitchBend(channel, state.pitch_bend);
}

bool MidiEngine::midiChannelNoteAllowed(uint8_t status, uint8_t velocity) const
{
    if ((status & 0xF0) != kNoteOn) {
        return true;
    }
    if (velocity == 0) {
        return true;
    }
    return channelAudible(status & 0x0F);
}

void MidiEngine::applyInboundChannelState(uint8_t status, uint8_t data1, uint8_t data2)
{
    const uint8_t ch = status & 0x0F;
    switch (status & 0xF0) {
    case 0x80:
    case 0x90:
        if ((status & 0xF0) == kNoteOn && data2 > 0) {
            if (channels_[ch].active_notes < 0xFF) {
                ++channels_[ch].active_notes;
            }
        } else if (channels_[ch].active_notes > 0) {
            --channels_[ch].active_notes;
        }
        break;
    case 0xB0:
        switch (data1) {
        case 7:
            channels_[ch].volume = data2;
            break;
        case 10:
            channels_[ch].pan = data2;
            break;
        case 11:
            channels_[ch].expression = data2;
            break;
        case 1:
            channels_[ch].vibrato = data2;
            break;
        case 64:
            channels_[ch].sustain = data2;
            break;
        case 91:
            channels_[ch].reverb = data2;
            break;
        case 93:
            channels_[ch].chorus = data2;
            break;
        default:
            break;
        }
        break;
    case 0xC0:
        channels_[ch].program = data1;
        break;
    case 0xE0:
        channels_[ch].pitch_bend = static_cast<int16_t>(((static_cast<int>(data2) << 7) | data1) - 8192);
        break;
    default:
        break;
    }
}

std::size_t MidiEngine::usbMidiPacketDataLen(uint8_t cin)
{
    switch (cin & 0x0F) {
    case 0x5:
    case 0xF:
        return 1;
    case 0x2:
    case 0x6:
    case 0xC:
    case 0xD:
        return 2;
    default:
        return 3;
    }
}

int MidiEngine::midiStatusDataLen(uint8_t status)
{
    if ((status & 0xF0) >= 0x80 && (status & 0xF0) <= 0xE0) {
        if ((status & 0xF0) == 0xC0 || (status & 0xF0) == 0xD0) {
            return 1;
        }
        return 2;
    }

    switch (status) {
    case 0xF1:
    case 0xF3:
        return 1;
    case 0xF2:
        return 2;
    default:
        return 0;
    }
}

} // namespace midi
