#pragma once
#include <cstdint>
#include <string>

inline std::string utf8(const std::wstring& s) {
    std::string out;
    const auto tail = [&](std::uint32_t v) { out += static_cast<char>(0x80 | (v & 63)); };
    for (std::size_t i = 0; i < s.size(); ++i) {
        std::uint32_t c = s[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < s.size()) c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00);
        if (c < 0x80) out += static_cast<char>(c);
        else if (c < 0x800) { out += static_cast<char>(0xC0 | c >> 6); tail(c); }
        else if (c < 0x10000) { out += static_cast<char>(0xE0 | c >> 12); tail(c >> 6); tail(c); }
        else { out += static_cast<char>(0xF0 | c >> 18); tail(c >> 12); tail(c >> 6); tail(c); }
    }
    return out;
}

inline std::wstring wide(const std::string& s) {
    std::wstring out;
    for (std::size_t i = 0; i < s.size();) {
        const auto b = static_cast<unsigned char>(s[i++]);
        int more = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : b >= 0xC0 ? 1 : 0;
        std::uint32_t c = more == 3 ? b & 7 : more == 2 ? b & 15 : more == 1 ? b & 31 : b;
        for (; more && i < s.size(); --more) c = c << 6 | (static_cast<unsigned char>(s[i++]) & 63);
        if (c >= 0x10000) { out += static_cast<wchar_t>(0xD800 + ((c - 0x10000) >> 10)); c = 0xDC00 + ((c - 0x10000) & 0x3FF); }
        out += static_cast<wchar_t>(c);
    }
    return out;
}
