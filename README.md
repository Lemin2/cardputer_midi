| Supported Targets | ESP32-H4 | ESP32-P4 | ESP32-S2 | ESP32-S3 |
| ----------------- | -------- | -------- | -------- | -------- |

# TinyUSB MIDI Device Example

(See the README.md file in the upper level 'examples' directory for more information about examples.)

This example shows how to set up ESP chip to work as a USB MIDI Device.
It outputs a MIDI note sequence via the native USB port.

As a USB stack, a TinyUSB component is used.

## How to use example

### Hardware Required

Any ESP board that have USB-OTG supported.

### M5Stack Cardputer Support

This project now includes board initialization for **M5Stack Cardputer**:

1. ST7789 screen initialization (SPI: SCLK=36, MOSI=35, DC=34, CS=37, RST=33, BL=38)
2. Keyboard matrix scan initialization (A0/A1/A2: GPIO8/9/11, columns: GPIO13/15/3/4/5/6/7)
3. On-screen MIDI status rendering (USB mount state, TX/RX counters, last TX/RX note, keyboard matrix position)
4. USB MIDI and PORT.A MIDI are bridged bidirectionally over UART MIDI (31250 baud, PORT.A TX=GPIO2, RX=GPIO1)
5. Cardputer keys can play notes directly; hold `Fn` for channel, volume, program, reverb, chorus, vibrato, mute/solo, master volume, octave, transpose and panic controls

### Module Architecture (C++)

- `app_main.cpp`: application bootstrap and task wiring
- `midi_engine.*`: MIDI engine and channel/control logic
- `midi_ui.*`: keyboard mapping and on-screen status rendering
- `cardputer_bsp.*`: board support package (LCD, keyboard matrix, UART MIDI)
- `usb_midi_device.*`: TinyUSB MIDI device setup and I/O abstraction

#### Key controls

- `q/w`: previous/next channel
- `1/2`: custom CC number down/up, `3/4`: custom CC value down/up (send on selected channel)
- `e/r`: master volume down/up
- `t/y`: channel volume down/up
- `u/i`: channel expression down/up
- `o/p`: program down/up
- `a/s`: pan left/right
- `d/f`: reverb down/up
- `g/h`: chorus down/up
- `j/k`: vibrato down/up
- `l`: mute toggle, `;`: solo toggle, `'`: sustain toggle
- `[`/`]`: pitch bend down/up, `Backspace`: all notes off, `M`: panic

#### Pin Assignment

_Note:_ In case your board doesn't have micro-USB connector connected to USB-OTG peripheral, you may have to DIY a cable and connect **D+** and **D-** to the pins listed below.

See common pin assignments for USB Device examples from [upper level](../../README.md#common-pin-assignments).

### Build and Flash

Build the project and flash it to the board, then run monitor tool to view serial output:

```bash
idf.py -p PORT flash monitor
```

(Replace PORT with the name of the serial port to use.)

(To exit the serial monitor, type ``Ctrl-]``.)

See the Getting Started Guide for full steps to configure and use ESP-IDF to build projects.

## MIDI output

You can use several programs on your computer to listen to the ESP's MIDI output depending on your operating system, e.g.:

* Windows: `MIDI-OX`
* Linux: `qsynth` with `qjackctl`
* macOS: `SimpleSynth`

## Example Output

After the flashing you should see the output at idf monitor:

```
I (285) example: USB initialization
I (285) tusb_desc:
┌─────────────────────────────────┐
│  USB Device Descriptor Summary  │
├───────────────────┬─────────────┤
│bDeviceClass       │ 0           │
├───────────────────┼─────────────┤
│bDeviceSubClass    │ 0           │
├───────────────────┼─────────────┤
│bDeviceProtocol    │ 0           │
├───────────────────┼─────────────┤
│bMaxPacketSize0    │ 64          │
├───────────────────┼─────────────┤
│idVendor           │ 0x303a      │
├───────────────────┼─────────────┤
│idProduct          │ 0x4008      │
├───────────────────┼─────────────┤
│bcdDevice          │ 0x100       │
├───────────────────┼─────────────┤
│iManufacturer      │ 0x1         │
├───────────────────┼─────────────┤
│iProduct           │ 0x2         │
├───────────────────┼─────────────┤
│iSerialNumber      │ 0x3         │
├───────────────────┼─────────────┤
│bNumConfigurations │ 0x1         │
└───────────────────┴─────────────┘
I (455) TinyUSB: TinyUSB Driver installed
I (465) example: USB initialization DONE
```

Disconnect UART-to-USB port and connect the native USB port to a computer then the device should show up as a USB MIDI Device while outputting notes.
