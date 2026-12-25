#include "usb.h"
#include <algorithm>

namespace {
// Binary Object Store: a list of capabilities. A USB 3 device sends it even when it is connected at USB 2 speed, and
// that is how you can tell that it could do better.
template <class F>
void eachCapability(const Bytes& d, F&& visit) {
    if (d.size() < 5 || d[1] != 0x0F) return;
    const std::size_t end = std::min<std::size_t>(d.size(), d[2] | d[3] << 8);
    for (std::size_t i = d[0]; i + 3 <= end && d[i] >= 3; i += d[i]) {
        if (i + d[i] > end || d[i + 1] != 0x10) return;
        visit(d[i + 2], d.data() + i, static_cast<std::size_t>(d[i]));
    }
}
}  // namespace

int ableFromBos(const Bytes& d) {
    int best = 0;
    eachCapability(d, [&](int type, const std::uint8_t* c, std::size_t length) {
        if (type == 0x03 && length >= 10 && (c[4] & 0x08)) best = std::max(best, 5000);
        if (type != 0x0A || length < 16) return;
        const int lanes = std::max(1, c[9] & 0x0F), count = (c[4] & 0x1F) + 1;
        for (int k = 0; k < count && 16u + 4u * k <= length; ++k) {
            const std::uint8_t* a = c + 12 + 4 * k;
            const int exponent = a[0] >> 4 & 3, mantissa = a[2] | a[3] << 8;
            best = std::max(best, (exponent == 3 ? mantissa * 1000 : exponent == 2 ? mantissa : 0) * lanes);
        }
    });
    return best;
}

Bytes containerFromBos(const Bytes& d) {
    Bytes out;
    eachCapability(d, [&](int type, const std::uint8_t* c, std::size_t length) {
        if (type == 0x04 && length >= 20 && std::any_of(c + 4, c + 20, [](std::uint8_t b) { return b != 0; })) out.assign(c + 4, c + 20);
    });
    return out;
}

Kind kindFromConfiguration(const Bytes& d) {
    // A device can be several things at once. A drive or a camera counts more than its buttons.
    const auto rank = [](Kind k) {
        switch (k) {
        case Kind::hub: return 7; case Kind::storage: return 6; case Kind::phone: return 5; case Kind::video: return 4;
        case Kind::network: return 3; case Kind::audio: return 2; case Kind::input: return 1; default: return 0;
        }
    };
    const auto kindOf = [](int interfaceClass) {
        switch (interfaceClass) {
        case 0x01: return Kind::audio; case 0x02: case 0x0A: return Kind::network; case 0x03: return Kind::input;
        case 0x06: return Kind::phone; case 0x08: return Kind::storage; case 0x09: return Kind::hub; case 0x0E: return Kind::video;
        default: return Kind::other;
        }
    };
    Kind best = Kind::other;
    for (std::size_t i = 0; i + 2 <= d.size() && d[i] >= 2; i += d[i]) {
        if (d[i + 1] != 0x04 || i + 9 > d.size()) continue;
        if (const Kind k = kindOf(d[i + 5]); rank(k) > rank(best)) best = k;
    }
    return best;
}
