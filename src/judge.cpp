#include "judge.h"
#include <cmath>

namespace {

struct Place {
    const Socket* socket;
    const Device* hub;             // null: plugged into the computer itself, or into a hub on its board
    const Finding* hubFinding;     // the hub's own problem, if it has one
};

/** What a link really carries for files, in MB/s, after overhead. */
double megabytes(int mbit) {
    if (mbit >= 20000) return 1900;
    if (mbit >= 10000) return 1000;
    if (mbit >= 5000) return 430;
    if (mbit >= 480) return 40;
    return mbit / 12.0;
}

std::wstring minutes(int mbit) {
    const double m = 100'000 / megabytes(mbit) / 60;
    if (m >= 90) return std::to_wstring(std::lround(m / 60)) + L" hours";
    if (m >= 1.5) return std::to_wstring(std::lround(m)) + L" minutes";
    return std::to_wstring(std::lround(m * 60)) + L" seconds";
}

std::wstring sockets(int count) {
    if (count < 0) return L"";
    if (count == 0) return L" All of them are taken, so swap it with something slow.";
    if (count == 1) return L" One is free.";
    return L" " + std::to_wstring(count) + L" are free.";
}

void look(const Device& d, const Place& at, int spare, std::vector<Finding>& out) {
    const Finding* mine = nullptr;
    Finding f;
    if (d.able > d.now && d.now > 0) {
        f.device = &d;
        f.hub = at.hub;
        if (d.now >= 5000) {
            f.cause = Cause::below10;
            f.why = L"The connection is USB 3, but stops at " + speedText(d.now) + L". The socket, " +
                    (at.hub ? L"the hub " : L"") + L"or the cable can't do more.";
            f.todo = L"For full speed, use a socket marked " + std::to_wstring(d.able / 1000) + L" and a cable rated for it.";
        } else if (at.hubFinding && at.hub) {
            f.cause = Cause::hubLink;
            f.why = at.hub->name + L" is a USB 3 hub, but is itself connected at " + speedText(at.hub->now) + L".";
            f.todo = at.hubFinding->todo;
        } else if (at.socket->usb3) {
            f.cause = Cause::cable;
            f.why = L"The socket does USB 3, but only the USB 2 wires are in use.";
            f.todo = L"Push the plug in all the way. If that doesn't help, change the cable: many of them only charge or do USB 2.";
        } else if (at.hub) {
            f.cause = Cause::hub;
            f.why = at.hub->name + L" is a USB 2 hub.";
            f.todo = L"Plug it straight into the computer or into a USB 3 hub.";
        } else if (at.socket->known) {
            f.cause = Cause::socket;
            f.why = L"This socket is USB 2.";
            f.todo = L"Move it to a USB 3 socket, they are often blue or marked SS." + sockets(spare);
        } else {
            f.cause = Cause::socketOrCable;
            f.why = L"It is connected at USB 2 speed. Windows can't tell whether this socket is USB 3.";
            f.todo = L"Try a blue socket or one marked SS first, then another cable.";
        }
        if (d.kind == Kind::storage) {
            f.cost = L"100 GB take " + minutes(d.now) + L" over this connection and " + minutes(d.able) + L" at full speed.";
        }
        out.push_back(f);
        mine = &f;
    }
    const bool onBoard = !at.socket->outside && !at.hub;
    for (const Socket& s : d.sockets) {
        if (s.device) look(*s.device, {&s, onBoard ? nullptr : &d, mine && mine->cause != Cause::below10 ? mine : nullptr}, spare, out);
    }
}

/** Calls back for every socket of the computer itself, also for those behind a hub on its board. */
template <class F>
void eachOwnSocket(const std::vector<Socket>& sockets, F&& visit) {
    for (const Socket& s : sockets) {
        if (!s.outside && s.device && s.device->kind == Kind::hub) eachOwnSocket(s.device->sockets, visit);
        else if (s.outside) visit(s);
    }
}

}  // namespace

std::wstring speedText(int mbit) {
    if (mbit <= 0) return L"unknown";
    if (mbit == 1) return L"1.5 Mbit/s";
    if (mbit < 1000) return std::to_wstring(mbit) + L" Mbit/s";
    return std::to_wstring(mbit / 1000) + L" Gbit/s";
}

int freeUsb3(const Computer& computer) {
    int count = 0;
    bool known = false;
    for (const Controller& c : computer) eachOwnSocket(c.sockets, [&](const Socket& s) {
        known |= s.known;
        if (s.usb3 && !s.device) ++count;
    });
    return known ? count : -1;
}

std::vector<Finding> judge(const Computer& computer) {
    std::vector<Finding> out;
    const int spare = freeUsb3(computer);
    for (const Controller& c : computer) for (const Socket& s : c.sockets) {
        if (s.device) look(*s.device, {&s, nullptr, nullptr}, spare, out);
    }
    return out;
}

std::vector<News> Watcher::look(const Computer& computer) {
    std::map<std::wstring, const Device*> now;
    const auto collect = [&](const auto& self, const std::vector<Socket>& sockets) -> void {
        for (const Socket& s : sockets) if (s.device) {
            now[s.device->id] = s.device.get();
            self(self, s.device->sockets);
        }
    };
    for (const Controller& c : computer) collect(collect, c.sockets);

    std::vector<News> out;
    const auto isNew = [&](const Device& d) {
        const auto before = present_.find(d.id);
        return started_ && (before == present_.end() || before->second != d.now);
    };
    std::map<std::wstring, int> slow;
    for (const Finding& f : judge(computer)) {
        const Device& d = *f.device;
        slow[d.id] = d.now;
        // With a slow hub in between, one message about the hub is enough.
        if (!isNew(d) || (f.cause == Cause::hubLink && isNew(*f.hub))) continue;
        out.push_back({d.name + L" runs at " + speedText(d.now) + L" and could do " + speedText(d.able), f.why + L" " + f.todo, d.id, false});
    }
    for (const auto& [id, d] : now) {
        const auto before = slow_.find(id);
        if (before != slow_.end() && !slow.contains(id) && isNew(*d)) {
            out.push_back({d->name + L" now runs at " + speedText(d->now), L"That is " + std::to_wstring((d->now + before->second / 2) / before->second) + L" times as fast as before.", id, true});
        }
    }
    // Keep what was slow while it is unplugged, to be able to say that another socket has helped.
    for (const auto& [id, d] : now) if (!slow.contains(id)) slow_.erase(id);
    for (const auto& [id, mbit] : slow) slow_[id] = mbit;
    present_.clear();
    for (const auto& [id, d] : now) present_[id] = d->now;
    started_ = true;
    return out;
}
