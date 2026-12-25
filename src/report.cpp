#include "report.h"
#include "text.h"
#include <algorithm>
#include <cstdio>

namespace {

std::wstring title(const Device& d) {
    std::wstring s = d.name;
    for (std::size_t i = 0; i < d.drives.size(); ++i) s += (i ? L", " : L" (") + std::wstring(1, d.drives[i]) + L":";
    return d.drives.empty() ? s : s + L")";
}

void line(const Socket& s, int depth, std::string& out) {
    if (!s.device) return;
    const Device& d = *s.device;
    std::string name = std::string(depth * 2, ' ') + utf8(title(d));
    if (name.size() < 44) name.resize(44, ' ');
    out += name + "  " + utf8(speedText(d.now));
    if (d.able > d.now) out += " of " + utf8(speedText(d.able));
    out += "\n";
    for (const Socket& inner : d.sockets) line(inner, depth + 1, out);
}

std::string quote(const std::wstring& s) {
    std::string out = "\"";
    for (const char c : utf8(s)) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (static_cast<unsigned char>(c) < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); out += b; }
        else out += c;
    }
    return out + "\"";
}

const char* word(Cause c) {
    switch (c) {
    case Cause::cable: return "cable"; case Cause::socket: return "socket"; case Cause::socketOrCable: return "socket or cable";
    case Cause::hub: return "hub"; case Cause::hubLink: return "connection of the hub"; default: return "below 10 Gbit/s";
    }
}

void json(const Socket& s, const std::vector<Finding>& findings, std::string& out) {
    out += "{\"number\":" + std::to_string(s.number) + ",\"usb3\":" + (s.known || s.usb3 ? s.usb3 ? "true" : "false" : "null");
    out += std::string(",\"typeC\":") + (s.typeC ? "true" : "false") + ",\"outside\":" + (s.outside ? "true" : "false");
    if (s.device) {
        const Device& d = *s.device;
        char ids[32];
        std::snprintf(ids, sizeof ids, "\"%04x:%04x\"", d.vendor, d.product);
        out += ",\"device\":{\"name\":" + quote(d.name) + ",\"usbId\":" + ids + ",\"mbitNow\":" + std::to_string(d.now) + ",\"mbitAble\":" + std::to_string(d.able);
        if (!d.drives.empty()) {
            out += ",\"drives\":[";
            for (std::size_t i = 0; i < d.drives.size(); ++i) out += (i ? "," : "") + quote(std::wstring(1, d.drives[i]));
            out += "]";
        }
        for (const Finding& f : findings) if (f.device == &d) {
            out += ",\"heldBackBy\":\"" + std::string(word(f.cause)) + "\",\"why\":" + quote(f.why) + ",\"todo\":" + quote(f.todo);
        }
        if (!d.sockets.empty()) {
            out += ",\"sockets\":[";
            for (std::size_t i = 0; i < d.sockets.size(); ++i) { if (i) out += ","; json(d.sockets[i], findings, out); }
            out += "]";
        }
        out += "}";
    }
    out += "}";
}

}  // namespace

std::string reportText(const Computer& computer) {
    std::string out;
    for (const Controller& c : computer) {
        out += utf8(c.name) + "\n";
        for (const Socket& s : c.sockets) line(s, 1, out);
    }
    const auto findings = judge(computer);
    for (const Finding& f : findings) {
        out += "\n" + utf8(title(*f.device)) + " could be " + std::to_string((f.device->able + f.device->now / 2) / f.device->now) + " times faster\n";
        out += "  " + utf8(f.why) + "\n  " + utf8(f.todo) + "\n";
        if (!f.cost.empty()) out += "  " + utf8(f.cost) + "\n";
    }
    const bool any = std::any_of(computer.begin(), computer.end(), [](const Controller& c) {
        return std::any_of(c.sockets.begin(), c.sockets.end(), [](const Socket& s) { return s.device != nullptr; });
    });
    if (!any) out += "No USB devices found.\n";
    else if (findings.empty()) out += "\nEverything runs as fast as it can.\n";
    if (const int spare = freeUsb3(computer); spare >= 0) out += "\nFree USB 3 sockets on the computer: " + std::to_string(spare) + "\n";
    return out;
}

std::string reportJson(const Computer& computer) {
    const auto findings = judge(computer);
    std::string out = "[";
    for (std::size_t i = 0; i < computer.size(); ++i) {
        out += (i ? "," : "") + std::string("{\"name\":") + quote(computer[i].name) + ",\"sockets\":[";
        for (std::size_t k = 0; k < computer[i].sockets.size(); ++k) { if (k) out += ","; json(computer[i].sockets[k], findings, out); }
        out += "]}";
    }
    return out + "]\n";
}
