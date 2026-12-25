// The facts as text, one line per port, so that a problem on somebody's computer can become a test.
#include "facts.h"
#include "text.h"
#include <algorithm>
#include <map>
#include <sstream>

namespace {

std::string hex(const Bytes& b) {
    std::string s;
    for (const std::uint8_t v : b) { s += "0123456789abcdef"[v >> 4]; s += "0123456789abcdef"[v & 15]; }
    return s;
}

Bytes unhex(const std::string& s) {
    Bytes b;
    for (std::size_t i = 0; i + 1 < s.size(); i += 2) b.push_back(static_cast<std::uint8_t>(std::stoi(s.substr(i, 2), nullptr, 16)));
    return b;
}

void write(const std::vector<PortFacts>& ports, int depth, std::ostringstream& out) {
    for (const PortFacts& p : ports) {
        out << std::string(2 * static_cast<std::size_t>(depth), ' ') << "port " << p.number;
        if (p.usb3) out << " usb3=1";
        if (p.partner) out << " partner=" << p.partner << " partnerhub=" << p.partnerHub;
        if (p.typeC) out << " c=1";
        if (!p.outside) out << " inside=1";
        if (const DeviceFacts* d = p.device.get()) {
            out << " id=" << hex({static_cast<std::uint8_t>(d->vendor >> 8), static_cast<std::uint8_t>(d->vendor & 255), static_cast<std::uint8_t>(d->product >> 8), static_cast<std::uint8_t>(d->product & 255)});
            out << " mbit=" << d->mbit;
            if (d->isHub) out << " hub=" << d->hub;
            if (d->isDisk) out << " disk=1";
            if (!d->drives.empty()) out << " drives=" << utf8(std::wstring(d->drives.begin(), d->drives.end()));
            if (!d->bos.empty()) out << " bos=" << hex(d->bos);
            if (!d->configuration.empty()) out << " config=" << hex(d->configuration);
            out << " name=" << utf8(d->name);
        }
        out << "\n";
        if (p.device) write(p.device->ports, depth + 1, out);
    }
}

}  // namespace

std::string factsToText(const Facts& facts) {
    std::ostringstream out;
    for (const ControllerFacts& c : facts) {
        out << "controller hub=" << c.hub << " name=" << utf8(c.name) << "\n";
        write(c.ports, 1, out);
    }
    return out.str();
}

Facts factsFromText(const std::string& text) {
    Facts out;
    std::vector<std::shared_ptr<DeviceFacts>> path;  // the hub at every depth
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::size_t start = line.find_first_not_of(' ');
        if (start == line.npos || line[start] == '#') continue;
        std::map<std::string, std::string> value;
        std::string rest = line.substr(start), name;
        if (const auto at = rest.find(" name="); at != rest.npos) { name = rest.substr(at + 6); rest.resize(at); }
        std::istringstream words(rest);
        std::string kind;
        words >> kind;
        for (std::string w; words >> w;) {
            const auto eq = w.find('=');
            value[eq == w.npos ? "number" : w.substr(0, eq)] = eq == w.npos ? w : w.substr(eq + 1);
        }
        const auto number = [&](const char* key) { const auto it = value.find(key); return it == value.end() ? 0 : std::stoi(it->second); };
        if (kind == "controller") {
            out.push_back({wide(name), number("hub"), {}});
            path.clear();
            continue;
        }
        const std::size_t depth = start / 2;
        if (kind != "port" || out.empty() || depth < 1 || depth > path.size() + 1) continue;
        PortFacts p;
        p.number = number("number");
        p.usb3 = number("usb3") != 0;
        p.partner = number("partner");
        p.partnerHub = number("partnerhub");
        p.typeC = number("c") != 0;
        p.outside = number("inside") == 0;
        if (value.contains("id")) {
            p.device = std::make_shared<DeviceFacts>();
            DeviceFacts& d = *p.device;
            const int ids = static_cast<int>(std::stoul(value["id"], nullptr, 16));
            d.vendor = static_cast<std::uint16_t>(ids >> 16);
            d.product = static_cast<std::uint16_t>(ids & 0xFFFF);
            d.mbit = number("mbit");
            d.hub = number("hub");
            d.isHub = d.hub != 0;
            d.isDisk = number("disk") != 0;
            for (const char c : value["drives"]) d.drives.push_back(static_cast<wchar_t>(c));
            d.bos = unhex(value["bos"]);
            d.configuration = unhex(value["config"]);
            d.name = wide(name);
            d.id = d.name;
        }
        path.resize(depth - 1);
        (depth == 1 ? out.back().ports : path.back()->ports).push_back(p);
        path.push_back(p.device ? p.device : std::make_shared<DeviceFacts>());
    }
    return out;
}
