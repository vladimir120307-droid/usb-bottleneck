// Decides which devices are held back, by what, and what to do about it.
#pragma once
#include "usb.h"
#include <map>

enum class Cause { cable, socket, socketOrCable, hub, hubLink, below10 };

struct Finding {
    const Device* device = nullptr;
    const Device* hub = nullptr;   // the hub that is in the way
    Cause cause{};
    std::wstring why, todo;
    std::wstring cost;             // what it means for copying, only for drives
};

std::vector<Finding> judge(const Computer& computer);

/** Something worth a notification after a device was plugged in. */
struct News {
    std::wstring title, text;
    std::wstring id;               // of the device
    bool good = false;             // it was slow before and is fast now
};

/** Remembers which devices were slow, so that it can say when moving the plug has helped. */
class Watcher {
public:
    /** The first call only takes a look, it reports nothing. */
    std::vector<News> look(const Computer& computer);

private:
    std::map<std::wstring, int> present_;   // speed by id
    std::map<std::wstring, int> slow_;      // speed it had when it was held back
    bool started_ = false;
};
/** Sockets on the computer itself that do USB 3 and have nothing in them. -1 if Windows doesn't know. */
int freeUsb3(const Computer& computer);
/** 480 -> "480 Mbit/s", 10000 -> "10 Gbit/s" */
std::wstring speedText(int mbit);
