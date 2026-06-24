#include "midi_ui.hpp"

#include <cctype>
#include <cstdio>
#include <cstring>

namespace ui {
namespace {

constexpr uint16_t kColorBlack = 0x0000;
constexpr uint16_t kColorWhite = 0xFFFF;
constexpr uint16_t kColorGreen = 0x07E0;
constexpr uint16_t kColorRed = 0xF800;

constexpr MidiUi::KeyLabel kKeyMap[MidiUi::kKeyRowCount][MidiUi::kKeyColCount] = {
    {
        {"`", "~"}, {"1", "!"}, {"2", "@"}, {"3", "#"}, {"4", "$"},
        {"5", "%"}, {"6", "^"}, {"7", "&"}, {"8", "*"}, {"9", "("},
        {"0", ")"}, {"-", "_"}, {"=", "+"}, {"Backspace", "Backspace"},
    },
    {
        {"Tab", "Tab"}, {"q", "Q"}, {"w", "W"}, {"e", "E"}, {"r", "R"},
        {"t", "T"}, {"y", "Y"}, {"u", "U"}, {"i", "I"}, {"o", "O"},
        {"p", "P"}, {"[", "{"}, {"]", "}"}, {"\\", "|"},
    },
    {
        {"Fn", "Fn"}, {"Shift", "Shift"}, {"a", "A"}, {"s", "S"}, {"d", "D"},
        {"f", "F"}, {"g", "G"}, {"h", "H"}, {"j", "J"}, {"k", "K"},
        {"l", "L"}, {";", ":"}, {"'", "\""}, {"Enter", "Enter"},
    },
    {
        {"Ctrl", "Ctrl"}, {"Opt", "Opt"}, {"Alt", "Alt"}, {"z", "Z"},
        {"x", "X"}, {"c", "C"}, {"v", "V"}, {"b", "B"}, {"n", "N"},
        {"m", "M"}, {",", "<"}, {".", ">"}, {"/", "?"}, {"Space", "Space"},
    },
};

constexpr int8_t kNoteMap[MidiUi::kKeyCount] = {
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, -1, -1, -1,
    -1, -1, 70, 71, 72, 73, 74, 75, 76, 77, 78, -1, -1, -1,
    -1, -1, -1, 79, 80, 81, 82, 83, 84, 85, -1, -1, -1, -1,
};

} // namespace

MidiUi::MidiUi(midi::MidiEngine &engine) : engine_(engine)
{
    key_notes_.fill(midi::kInvalidNote);
    key_channels_.fill(0);
}

void MidiUi::handleKeyboardState(uint64_t pressed_mask)
{
    const bool fn_held = keyIsDown(pressed_mask, kFnRow, kFnCol);
    const bool shift_held = keyIsDown(pressed_mask, kShiftRow, kShiftCol);
    const uint64_t newly_pressed = pressed_mask & ~previous_key_mask_;
    const uint64_t newly_released = previous_key_mask_ & ~pressed_mask;

    for (int row = 0; row < kKeyRowCount; ++row) {
        for (int col = 0; col < kKeyColCount; ++col) {
            const uint64_t bit = (1ULL << keyIndex(row, col));
            if ((newly_pressed & bit) != 0U) {
                const KeyLabel &key = keyAt(row, col);
                if (fn_held) {
                    handleControlPress(row, col);
                } else if (keyIsLetterLabel(key.base)) {
                    handlePlayPress(row, col, shift_held);
                } else if (keyIs(key, "Tab")) {
                    engine_.cycleViewPage(shift_held ? -1 : 1);
                } else if (keyIs(key, "Ctrl")) {
                    engine_.panicAll();
                }
            }

            if ((newly_released & bit) != 0U) {
                const KeyLabel &key = keyAt(row, col);
                if (!fn_held && keyIsLetterLabel(key.base)) {
                    handlePlayRelease(row, col);
                }
            }
        }
    }

    previous_key_mask_ = pressed_mask;
}

void MidiUi::render(const midi::MidiSnapshot &snapshot)
{
    char line_title[32];
    char line_summary[48];
    char line_detail[48];
    char line_page[32];
    char line_channel[4][40];

    const uint8_t page_base = static_cast<uint8_t>((snapshot.ui.view_page & 0x03U) * 4U);
    const midi::MidiChannelState &selected = snapshot.channels[snapshot.ui.selected_channel];

    std::snprintf(line_title, sizeof(line_title), "MIDI PERFORMANCE");
    std::snprintf(
        line_summary,
        sizeof(line_summary),
        "CH%02u PG%03u MV%03u VL%03u",
        snapshot.ui.selected_channel,
        selected.program,
        snapshot.ui.master_volume,
        snapshot.ui.velocity);
    std::snprintf(
        line_detail,
        sizeof(line_detail),
        "PA%03u RV%03u CH%03u VB%03u PB%+04d",
        selected.pan,
        selected.reverb,
        selected.chorus,
        selected.vibrato,
        selected.pitch_bend);
    std::snprintf(
        line_page,
        sizeof(line_page),
        "PAGE%u OCT%+d TR%+d",
        snapshot.ui.view_page,
        snapshot.ui.octave,
        snapshot.ui.transpose);

    clear(kColorBlack);
    drawText(6, 4, line_title, kColorWhite, 2);
    drawText(6, 22, line_summary, kColorGreen, 1);
    drawText(6, 34, line_detail, kColorWhite, 1);
    drawText(6, 46, line_page, kColorWhite, 1);
    std::snprintf(line_page, sizeof(line_page), "CC%03u=%03u", snapshot.ui.custom_cc_num, snapshot.ui.custom_cc_value);
    drawText(126, 46, line_page, kColorGreen, 1);

    for (uint8_t i = 0; i < 4; ++i) {
        const uint8_t channel = page_base + i;
        const midi::MidiChannelState &state = snapshot.channels[channel];
        std::snprintf(
            line_channel[i],
            sizeof(line_channel[i]),
            "%cCH%02u P%03u V%03u E%03u N%02u %c%c",
            channel == snapshot.ui.selected_channel ? '>' : ' ',
            channel,
            state.program,
            state.volume,
            state.expression,
            state.active_notes,
            state.mute ? 'M' : '-',
            state.solo ? 'S' : '-');
        drawText(6, 60 + (i * 18), line_channel[i], channel == snapshot.ui.selected_channel ? kColorGreen : kColorWhite, 1);
    }

    drawText(6, 122, "FN 1/2 CC# 3/4 CCV Q/W CH E/R MSTR", kColorRed, 1);
}

const uint16_t *MidiUi::framebuffer() const
{
    return framebuffer_.data();
}

int MidiUi::keyIndex(int row, int col)
{
    return row * kKeyColCount + col;
}

const MidiUi::KeyLabel &MidiUi::keyAt(int row, int col)
{
    return kKeyMap[row][col];
}

bool MidiUi::keyIsDown(uint64_t mask, int row, int col)
{
    return (mask & (1ULL << keyIndex(row, col))) != 0U;
}

bool MidiUi::keyIs(const KeyLabel &key, const char *name)
{
    return std::strcmp(key.base, name) == 0;
}

bool MidiUi::keyIsLetterLabel(const char *label)
{
    return label != nullptr && label[0] != '\0' && label[1] == '\0' && std::isalpha(static_cast<unsigned char>(label[0])) != 0;
}

int MidiUi::noteForKey(int row, int col, bool shift_held) const
{
    int note = kNoteMap[keyIndex(row, col)];
    if (note < 0) {
        return -1;
    }

    if (shift_held) {
        note += 12;
    }

    const midi::MidiSnapshot snapshot = engine_.snapshot();
    note += snapshot.ui.transpose + (snapshot.ui.octave * 12);
    if (note < 0 || note > 127) {
        return -1;
    }
    return note;
}

void MidiUi::handlePlayPress(int row, int col, bool shift_held)
{
    const int note = noteForKey(row, col, shift_held);
    if (note < 0) {
        return;
    }

    const uint8_t channel = engine_.keyboardNoteOn(static_cast<uint8_t>(note));
    if (channel == midi::kInvalidNote) {
        return;
    }

    const int idx = keyIndex(row, col);
    key_notes_[idx] = static_cast<uint8_t>(note);
    key_channels_[idx] = channel;
}

void MidiUi::handlePlayRelease(int row, int col)
{
    const int idx = keyIndex(row, col);
    if (key_notes_[idx] == midi::kInvalidNote) {
        return;
    }

    engine_.keyboardNoteOff(key_channels_[idx], key_notes_[idx]);
    key_notes_[idx] = midi::kInvalidNote;
    key_channels_[idx] = 0;
}

void MidiUi::handleControlPress(int row, int col)
{
    const KeyLabel &key = keyAt(row, col);
    if (keyIs(key, "Tab")) {
        engine_.cycleViewPage(1);
        return;
    }
    if (keyIs(key, "Ctrl")) {
        engine_.panicAll();
        return;
    }
    if (keyIs(key, "Space")) {
        engine_.toggleSustainSelected();
        return;
    }
    if (keyIs(key, "Fn") || keyIs(key, "Shift")) {
        return;
    }

    if (row == 1) {
        switch (col) {
        case 1: engine_.selectChannelDelta(-1); return;
        case 2: engine_.selectChannelDelta(1); return;
        case 3: engine_.adjustMasterVolume(-4); return;
        case 4: engine_.adjustMasterVolume(4); return;
        case 5: engine_.adjustChannelVolume(-4); return;
        case 6: engine_.adjustChannelVolume(4); return;
        case 7: engine_.adjustChannelExpression(-4); return;
        case 8: engine_.adjustChannelExpression(4); return;
        case 9: engine_.adjustChannelProgram(-1); return;
        case 10: engine_.adjustChannelProgram(1); return;
        case 11: engine_.adjustPitchBend(-256); return;
        case 12: engine_.adjustPitchBend(256); return;
        default:
            return;
        }
    }

    if (row == 0) {
        switch (col) {
        case 1: engine_.adjustCustomCcNumber(-1); return;
        case 2: engine_.adjustCustomCcNumber(1); return;
        case 3: engine_.adjustCustomCcValue(-4); return;
        case 4: engine_.adjustCustomCcValue(4); return;
        case 13: engine_.allNotesOffSelected(); return;
        default:
            return;
        }
    }

    if (row == 2) {
        switch (col) {
        case 2: engine_.adjustChannelPan(-4); return;
        case 3: engine_.adjustChannelPan(4); return;
        case 4: engine_.adjustChannelEffect(midi::ChannelEffect::Reverb, -4); return;
        case 5: engine_.adjustChannelEffect(midi::ChannelEffect::Reverb, 4); return;
        case 6: engine_.adjustChannelEffect(midi::ChannelEffect::Chorus, -4); return;
        case 7: engine_.adjustChannelEffect(midi::ChannelEffect::Chorus, 4); return;
        case 8: engine_.adjustChannelEffect(midi::ChannelEffect::Vibrato, -4); return;
        case 9: engine_.adjustChannelEffect(midi::ChannelEffect::Vibrato, 4); return;
        case 10: engine_.toggleMuteSelected(); return;
        case 11: engine_.toggleSoloSelected(); return;
        case 12: engine_.toggleSustainSelected(); return;
        case 13: engine_.refreshSelectedChannelState(); return;
        default:
            return;
        }
    }

    if (row == 3) {
        switch (col) {
        case 3: engine_.adjustTranspose(-1); return;
        case 4: engine_.adjustTranspose(1); return;
        case 5: engine_.adjustOctave(-1); return;
        case 6: engine_.adjustOctave(1); return;
        case 7: engine_.adjustVelocity(-4); return;
        case 8: engine_.adjustVelocity(4); return;
        case 9: engine_.allNotesOffSelected(); return;
        case 10: engine_.panicAll(); return;
        case 11: engine_.cycleViewPage(-1); return;
        case 12: engine_.cycleViewPage(1); return;
        default:
            return;
        }
    }
}

void MidiUi::clear(uint16_t color)
{
    framebuffer_.fill(color);
}

void MidiUi::drawChar(int x, int y, char c, uint16_t color, uint8_t scale)
{
    const uint8_t *glyph = glyphForChar(c);
    for (int gx = 0; gx < 5; ++gx) {
        const uint8_t line = glyph[gx];
        for (int gy = 0; gy < 7; ++gy) {
            if ((line & (1U << gy)) == 0U) {
                continue;
            }
            for (int sx = 0; sx < scale; ++sx) {
                for (int sy = 0; sy < scale; ++sy) {
                    const int px = x + (gx * scale) + sx;
                    const int py = y + (gy * scale) + sy;
                    if (px >= 0 && px < board::CardputerBsp::kDisplayWidth && py >= 0 && py < board::CardputerBsp::kDisplayHeight) {
                        framebuffer_[(py * board::CardputerBsp::kDisplayWidth) + px] = color;
                    }
                }
            }
        }
    }
}

void MidiUi::drawText(int x, int y, const char *text, uint16_t color, uint8_t scale)
{
    while (*text != '\0') {
        drawChar(x, y, *text, color, scale);
        x += (6 * scale);
        ++text;
    }
}

const uint8_t *MidiUi::glyphForChar(char c)
{
    static const uint8_t glyph_space[5] = {0x00, 0x00, 0x00, 0x00, 0x00};
    static const uint8_t glyph_dash[5] = {0x08, 0x08, 0x08, 0x08, 0x08};
    static const uint8_t glyph_colon[5] = {0x00, 0x36, 0x36, 0x00, 0x00};
    static const uint8_t glyph_0[5] = {0x3E, 0x51, 0x49, 0x45, 0x3E};
    static const uint8_t glyph_1[5] = {0x00, 0x42, 0x7F, 0x40, 0x00};
    static const uint8_t glyph_2[5] = {0x42, 0x61, 0x51, 0x49, 0x46};
    static const uint8_t glyph_3[5] = {0x21, 0x41, 0x45, 0x4B, 0x31};
    static const uint8_t glyph_4[5] = {0x18, 0x14, 0x12, 0x7F, 0x10};
    static const uint8_t glyph_5[5] = {0x27, 0x45, 0x45, 0x45, 0x39};
    static const uint8_t glyph_6[5] = {0x3C, 0x4A, 0x49, 0x49, 0x30};
    static const uint8_t glyph_7[5] = {0x01, 0x71, 0x09, 0x05, 0x03};
    static const uint8_t glyph_8[5] = {0x36, 0x49, 0x49, 0x49, 0x36};
    static const uint8_t glyph_9[5] = {0x06, 0x49, 0x49, 0x29, 0x1E};
    static const uint8_t glyph_A[5] = {0x7E, 0x11, 0x11, 0x11, 0x7E};
    static const uint8_t glyph_B[5] = {0x7F, 0x49, 0x49, 0x49, 0x36};
    static const uint8_t glyph_C[5] = {0x3E, 0x41, 0x41, 0x41, 0x22};
    static const uint8_t glyph_D[5] = {0x7F, 0x41, 0x41, 0x22, 0x1C};
    static const uint8_t glyph_E[5] = {0x7F, 0x49, 0x49, 0x49, 0x41};
    static const uint8_t glyph_H[5] = {0x7F, 0x08, 0x08, 0x08, 0x7F};
    static const uint8_t glyph_I[5] = {0x00, 0x41, 0x7F, 0x41, 0x00};
    static const uint8_t glyph_K[5] = {0x7F, 0x08, 0x14, 0x22, 0x41};
    static const uint8_t glyph_L[5] = {0x7F, 0x40, 0x40, 0x40, 0x40};
    static const uint8_t glyph_M[5] = {0x7F, 0x02, 0x04, 0x02, 0x7F};
    static const uint8_t glyph_N[5] = {0x7F, 0x04, 0x08, 0x10, 0x7F};
    static const uint8_t glyph_O[5] = {0x3E, 0x41, 0x41, 0x41, 0x3E};
    static const uint8_t glyph_R[5] = {0x7F, 0x09, 0x19, 0x29, 0x46};
    static const uint8_t glyph_S[5] = {0x46, 0x49, 0x49, 0x49, 0x31};
    static const uint8_t glyph_T[5] = {0x01, 0x01, 0x7F, 0x01, 0x01};
    static const uint8_t glyph_U[5] = {0x3F, 0x40, 0x40, 0x40, 0x3F};
    static const uint8_t glyph_X[5] = {0x63, 0x14, 0x08, 0x14, 0x63};
    static const uint8_t glyph_Y[5] = {0x03, 0x04, 0x78, 0x04, 0x03};

    switch (c) {
    case ' ':
        return glyph_space;
    case '-':
        return glyph_dash;
    case ':':
        return glyph_colon;
    case '0':
        return glyph_0;
    case '1':
        return glyph_1;
    case '2':
        return glyph_2;
    case '3':
        return glyph_3;
    case '4':
        return glyph_4;
    case '5':
        return glyph_5;
    case '6':
        return glyph_6;
    case '7':
        return glyph_7;
    case '8':
        return glyph_8;
    case '9':
        return glyph_9;
    case 'A':
        return glyph_A;
    case 'B':
        return glyph_B;
    case 'C':
        return glyph_C;
    case 'D':
        return glyph_D;
    case 'E':
        return glyph_E;
    case 'H':
        return glyph_H;
    case 'I':
        return glyph_I;
    case 'K':
        return glyph_K;
    case 'L':
        return glyph_L;
    case 'M':
        return glyph_M;
    case 'N':
        return glyph_N;
    case 'O':
        return glyph_O;
    case 'R':
        return glyph_R;
    case 'S':
        return glyph_S;
    case 'T':
        return glyph_T;
    case 'U':
        return glyph_U;
    case 'X':
        return glyph_X;
    case 'Y':
        return glyph_Y;
    default:
        return glyph_space;
    }
}

} // namespace ui
