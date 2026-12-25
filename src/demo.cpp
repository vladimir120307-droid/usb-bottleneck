#include "usb.h"

namespace {
std::shared_ptr<Device> device(const wchar_t* name, int now, int able, Kind kind, std::vector<wchar_t> drives = {}) {
    auto d = std::make_shared<Device>();
    d->name = name; d->id = name; d->now = now; d->able = able; d->kind = kind; d->drives = std::move(drives);
    return d;
}
Socket socket(int number, bool usb3, std::shared_ptr<Device> d = nullptr) {
    Socket s;
    s.number = number; s.usb3 = usb3; s.known = true; s.device = std::move(d);
    return s;
}
}  // namespace

Computer demoComputer(int step) {
    auto hub = device(L"Desk hub", 5000, 5000, Kind::hub);
    hub->sockets = {
        socket(1, true, device(L"Ethernet adapter", 5000, 5000, Kind::network)),
        socket(2, true, step == 0 ? device(L"Portable SSD", 480, 10000, Kind::storage, {L'E'}) : nullptr),
        socket(3, true),
    };
    Controller c;
    c.name = L"USB 3.2 controller";
    c.sockets = {
        socket(1, true, hub), socket(2, false, device(L"Webcam 4K", 480, 5000, Kind::video)), socket(3, true, step == 2 ? device(L"Portable SSD", 10000, 10000, Kind::storage, {L'E'}) : nullptr),
        socket(4, false, device(L"Keyboard", 12, 12, Kind::input)), socket(5, false, device(L"Mouse", 12, 12, Kind::input)), socket(6, true),
        socket(7, true, device(L"Backup drive", 5000, 5000, Kind::storage, {L'F'})),
    };
    return {c};
}
