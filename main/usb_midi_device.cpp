#include "usb_midi_device.hpp"

#include "esp_check.h"
#include "esp_log.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"

namespace usb {
namespace {

constexpr char kTag[] = "usb_midi";

enum InterfaceCount {
#if CFG_TUD_MIDI
    kItfNumMidi = 0,
    kItfNumMidiStreaming,
#endif
    kItfCount,
};

enum UsbEndpoints {
    kEndpointEmpty = 0,
#if CFG_TUD_MIDI
    kEndpointMidi,
#endif
};

constexpr std::size_t kDescriptorTotalLen = TUD_CONFIG_DESC_LEN + CFG_TUD_MIDI * TUD_MIDI_DESC_LEN;

static const char kLangId[] = {static_cast<char>(0x09), static_cast<char>(0x04), '\0'};
static const char *kStringDescriptors[] = {
    kLangId,
    "M5Stack",
    "Cardputer MIDI",
    "123456",
    "Cardputer MIDI",
};

static const uint8_t kMidiConfigDescriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, kItfCount, 0, kDescriptorTotalLen, 0, 100),
    TUD_MIDI_DESCRIPTOR(kItfNumMidi, 4, kEndpointMidi, (0x80 | kEndpointMidi), 64),
};

#if (TUD_OPT_HIGH_SPEED)
static const uint8_t kMidiHsConfigDescriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, kItfCount, 0, kDescriptorTotalLen, 0, 100),
    TUD_MIDI_DESCRIPTOR(kItfNumMidi, 4, kEndpointMidi, (0x80 | kEndpointMidi), 512),
};
#endif

} // namespace

void UsbMidiDevice::initialize()
{
    ESP_LOGI(kTag, "USB initialization");

    tinyusb_config_t config = TINYUSB_DEFAULT_CONFIG();
    config.descriptor.string = kStringDescriptors;
    config.descriptor.string_count = sizeof(kStringDescriptors) / sizeof(kStringDescriptors[0]);
    config.descriptor.full_speed_config = kMidiConfigDescriptor;
#if (TUD_OPT_HIGH_SPEED)
    config.descriptor.high_speed_config = kMidiHsConfigDescriptor;
    config.descriptor.qualifier = nullptr;
#endif

    ESP_ERROR_CHECK(tinyusb_driver_install(&config));
    ESP_LOGI(kTag, "USB initialization DONE");
}

bool UsbMidiDevice::mounted() const
{
    return tud_midi_mounted();
}

bool UsbMidiDevice::available() const
{
    return tud_midi_available() > 0;
}

bool UsbMidiDevice::readPacket(uint8_t packet[4]) const
{
    return tud_midi_packet_read(packet);
}

void UsbMidiDevice::write(const uint8_t *data, std::size_t len) const
{
    if (!mounted()) {
        return;
    }
    tud_midi_stream_write(0, data, len);
}

} // namespace usb
