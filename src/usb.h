// The sockets of this computer and what is plugged into them.
#pragma once
#include "facts.h"

enum class Kind { other, storage, hub, video, audio, input, network, phone };

struct Socket;

struct Device {
    std::wstring name;
    std::wstring id;               // stays the same wherever it is plugged in, if the device has a serial number
    std::vector<wchar_t> drives;   // letters
    std::uint16_t vendor = 0, product = 0;
    int now = 0;                   // Mbit/s it is connected at
    int able = 0;                  // Mbit/s it says it can do
    Kind kind = Kind::other;
    std::vector<Socket> sockets;   // only hubs have them
};

struct Socket {
    int number = 0;
    bool usb3 = false;             // has the wires for USB 3
    bool known = false;            // false: Windows doesn't say which ports share a plug, so usb3 may be wrong
    bool typeC = false;
    bool outside = true;           // you can plug something in
    std::shared_ptr<Device> device;
};

struct Controller {
    std::wstring name;
    std::vector<Socket> sockets;
};

using Computer = std::vector<Controller>;

/** Puts the two ports of a plug together, and the two halves of a USB 3 hub. */
Computer understand(const Facts& facts);
/** A made-up computer for the pictures and for trying the window. Step 1: the slow drive is unplugged. Step 2: it is back in a better socket. */
Computer demoComputer(int step = 0);

int ableFromBos(const Bytes& descriptor);
/** The id that both halves of a hub have in common. Empty if there is none. */
Bytes containerFromBos(const Bytes& descriptor);
Kind kindFromConfiguration(const Bytes& descriptor);
