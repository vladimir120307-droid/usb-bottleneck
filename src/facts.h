// What Windows says about the USB ports, before anyone draws conclusions. `usb-list --raw` prints it, the tests read it.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

using Bytes = std::vector<std::uint8_t>;

struct PortFacts;

struct DeviceFacts {
    std::uint16_t vendor = 0, product = 0;
    int mbit = 0;                    // speed of the connection
    bool isHub = false;
    Bytes bos, configuration;        // descriptors as the device sent them
    std::wstring name, id;
    std::vector<wchar_t> drives;
    bool isDisk = false;
    int hub = 0;                     // number of this hub, counted from 1 in the order they were found
    std::vector<PortFacts> ports;
};

struct PortFacts {
    int number = 0;
    bool usb3 = false;               // the port speaks USB 3. Plugs that do have a second port for the USB 2 wires.
    int partner = 0, partnerHub = 0; // the other port of the same plug, 0 if Windows doesn't say
    bool typeC = false, outside = true;
    std::shared_ptr<DeviceFacts> device;
};

struct ControllerFacts {
    std::wstring name;
    int hub = 0;
    std::vector<PortFacts> ports;
};

using Facts = std::vector<ControllerFacts>;

/** Asks Windows. Needs no administrator. */
Facts readFacts();

std::string factsToText(const Facts& facts);
Facts factsFromText(const std::string& text);
