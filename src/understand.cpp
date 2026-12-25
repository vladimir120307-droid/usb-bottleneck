#include "usb.h"
#include <algorithm>
#include <map>

namespace {

struct Builder {
    std::map<int, const std::vector<PortFacts>*> hubs;  // by number
    // The USB 2 half of a hub whose USB 3 half is connected too, and the other way round.
    std::map<const DeviceFacts*, const DeviceFacts*> fast, slow;

    void collect(const std::vector<PortFacts>& ports, std::vector<const DeviceFacts*>& found) {
        for (const PortFacts& p : ports) if (p.device && p.device->isHub) {
            hubs[p.device->hub] = &p.device->ports;
            found.push_back(p.device.get());
            collect(p.device->ports, found);
        }
    }

    const DeviceFacts* across(const PortFacts& p) const {
        const auto hub = hubs.find(p.partnerHub);
        if (!p.partner || hub == hubs.end()) return nullptr;
        for (const PortFacts& q : *hub->second) if (q.number == p.partner) return q.device.get();
        return nullptr;
    }

    void pairAcross(const std::vector<PortFacts>& ports) {
        for (const PortFacts& p : ports) {
            if (!p.device || !p.device->isHub) continue;
            const DeviceFacts* other = across(p);
            if (other && other->isHub && p.device->mbit <= 480 && other->mbit >= 5000) join(p.device.get(), other);
            pairAcross(p.device->ports);
        }
    }

    void join(const DeviceFacts* usb2, const DeviceFacts* usb3) {
        if (fast.contains(usb2) || slow.contains(usb3)) return;
        fast[usb2] = usb3;
        slow[usb3] = usb2;
    }

    /** Every USB 3 hub is two hubs in one housing. They have the same container id, and they are in the same plug. */
    void pairHalves(const std::vector<PortFacts>& ports) {
        std::vector<const DeviceFacts*> found;
        collect(ports, found);
        pairAcross(ports);
        for (const auto same : {+[](const DeviceFacts& a, const DeviceFacts& b) { return !containerFromBos(a.bos).empty() && containerFromBos(a.bos) == containerFromBos(b.bos); },
                                +[](const DeviceFacts& a, const DeviceFacts& b) { return a.vendor == b.vendor && ableFromBos(a.bos) >= 5000 && a.ports.size() == b.ports.size(); }}) {
            for (const DeviceFacts* a : found) for (const DeviceFacts* b : found) {
                if (a->mbit <= 480 && b->mbit >= 5000 && !fast.contains(a) && !slow.contains(b) && same(*a, *b)) join(a, b);
            }
        }
    }

    std::shared_ptr<Device> device(const DeviceFacts& f) const {
        auto d = std::make_shared<Device>();
        d->name = f.name;
        d->id = f.id;
        d->drives = f.drives;
        d->vendor = f.vendor;
        d->product = f.product;
        d->now = f.mbit;
        d->able = std::max(f.mbit, ableFromBos(f.bos));
        d->kind = f.isHub ? Kind::hub : f.isDisk ? Kind::storage : kindFromConfiguration(f.configuration);
        if (!f.isHub) return d;
        const auto usb2 = slow.find(&f);
        if (usb2 == slow.end()) d->sockets = sockets(f.ports, f.hub, false);
        else d->sockets = bothHalves(f, *usb2->second);
        return d;
    }

    /** Windows usually knows which ports of the two halves share a plug. If not, they have the same number. */
    std::vector<Socket> bothHalves(const DeviceFacts& usb3, const DeviceFacts& usb2) const {
        std::map<int, Socket> plugs;
        std::vector<Socket> extra;
        for (const auto* half : {&usb3.ports, &usb2.ports}) for (const PortFacts& p : *half) {
            const bool isUsb3 = half == &usb3.ports;
            // A Type-C plug can have two USB 3 ports, one for each way round.
            const int number = isUsb3 && p.partner && p.partnerHub == usb2.hub ? p.partner : p.number;
            Socket& s = plugs[number];
            s.number = number;
            s.known = true;
            s.usb3 |= isUsb3;
            s.typeC |= p.typeC;
            s.outside &= p.outside;
            if (!p.device || fast.contains(p.device.get())) continue;
            if (!s.device) s.device = device(*p.device);
            else { Socket second = s; second.device = device(*p.device); extra.push_back(std::move(second)); }
        }
        std::vector<Socket> out;
        for (auto& [number, s] : plugs) out.push_back(std::move(s));
        out.insert(out.end(), extra.begin(), extra.end());
        return out;
    }

    std::vector<Socket> sockets(const std::vector<PortFacts>& ports, int hub, bool root) const {
        const bool pairs = std::any_of(ports.begin(), ports.end(), [](const PortFacts& p) { return p.partner != 0; });
        const auto partner = [&](const PortFacts& p) -> const PortFacts* {
            if (!p.partner || (p.partnerHub && p.partnerHub != hub)) return nullptr;
            for (const PortFacts& q : ports) if (q.number == p.partner) return &q;
            return nullptr;
        };
        std::vector<Socket> out;
        for (const PortFacts& p : ports) {
            const bool shown = p.device && !fast.contains(p.device.get());
            const PortFacts* other = partner(p);
            // One plug, two ports: leave out the one that has nothing to show.
            if (!shown && other) {
                const bool otherShown = other->device && !fast.contains(other->device.get());
                if (otherShown || other->number < p.number) continue;
            }
            // The empty USB 2 port behind a USB 3 hub.
            if (!shown && p.device) continue;
            Socket s;
            s.number = other ? std::min(p.number, other->number) : p.number;
            s.usb3 = p.usb3 || p.partner;
            // A hub without a USB 3 half has no USB 3 sockets, that much is certain.
            s.known = !root || pairs || p.usb3;
            s.typeC = p.typeC;
            s.outside = p.outside;
            if (shown) s.device = device(*p.device);
            out.push_back(std::move(s));
        }
        std::stable_sort(out.begin(), out.end(), [](const Socket& a, const Socket& b) { return a.number < b.number; });
        return out;
    }
};

}  // namespace

Computer understand(const Facts& facts) {
    Computer out;
    for (const ControllerFacts& c : facts) {
        Builder b;
        b.hubs[c.hub] = &c.ports;
        b.pairHalves(c.ports);
        out.push_back({c.name, b.sockets(c.ports, c.hub, true)});
    }
    return out;
}
