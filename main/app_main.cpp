#include "cardputer_bsp.hpp"
#include "midi_engine.hpp"
#include "midi_ui.hpp"
#include "usb_midi_device.hpp"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace {

constexpr char kTag[] = "app";

class MidiApplication final : public midi::MidiOutputSink {
public:
    MidiApplication() : engine_( *this), ui_(engine_)
    {
    }

    void run()
    {
        engine_.initialize();

        board_.initializeDisplay();
        board_.initializeKeyboard();
        board_.initializeMidiUart();

        xTaskCreate(&MidiApplication::statusTaskEntry, "status_display_task", 6 * 1024, this, 4, nullptr);
        xTaskCreate(&MidiApplication::keyboardTaskEntry, "keyboard_scan_task", 3 * 1024, this, 4, nullptr);

        usb_.initialize();
        engine_.setUsbMounted(usb_.mounted());
        engine_.syncAllChannels();

        ESP_LOGI(kTag, "MIDI bridge task init");
        xTaskCreate(&MidiApplication::usbBridgeTaskEntry, "midi_bridge_usb_to_porta_task", 4 * 1024, this, 5, nullptr);
        xTaskCreate(&MidiApplication::portaBridgeTaskEntry, "midi_bridge_porta_to_usb_task", 4 * 1024, this, 5, nullptr);
    }

    void writeUsb(const uint8_t *data, std::size_t len) override
    {
        usb_.write(data, len);
    }

    void writePortA(const uint8_t *data, std::size_t len) override
    {
        board_.writeMidi(data, len);
    }

private:
    static void statusTaskEntry(void *ctx)
    {
        static_cast<MidiApplication *>(ctx)->statusTask();
    }

    static void keyboardTaskEntry(void *ctx)
    {
        static_cast<MidiApplication *>(ctx)->keyboardTask();
    }

    static void usbBridgeTaskEntry(void *ctx)
    {
        static_cast<MidiApplication *>(ctx)->usbBridgeTask();
    }

    static void portaBridgeTaskEntry(void *ctx)
    {
        static_cast<MidiApplication *>(ctx)->portaBridgeTask();
    }

    void statusTask()
    {
        for (;;) {
            engine_.setUsbMounted(usb_.mounted());
            ui_.render(engine_.snapshot());
            board_.presentFrame(ui_.framebuffer());
            vTaskDelay(pdMS_TO_TICKS(120));
        }
    }

    void keyboardTask()
    {
        for (;;) {
            ui_.handleKeyboardState(board_.scanKeyboardState());
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }

    void usbBridgeTask()
    {
        uint8_t packet[4] = {0};
        for (;;) {
            while (usb_.available()) {
                if (usb_.readPacket(packet)) {
                    engine_.processUsbPacket(packet);
                }
            }
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    }

    void portaBridgeTask()
    {
        uint8_t byte = 0;
        for (;;) {
            if (board_.readMidiByte(&byte, pdMS_TO_TICKS(10)) > 0) {
                engine_.processPortaByte(byte);
            }
        }
    }

    board::CardputerBsp board_{};
    usb::UsbMidiDevice usb_{};
    midi::MidiEngine engine_;
    ui::MidiUi ui_;
};

} // namespace

extern "C" void app_main(void)
{
    static MidiApplication application;
    application.run();
}
