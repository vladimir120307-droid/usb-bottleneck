// Descriptors as real devices send them, and every way to be held back.
#include "judge.h"
#include "report.h"
#include "text.h"
#include <fstream>
#include <iostream>
#include <sstream>

static int failed = 0, passed = 0;
#define CHECK(...) ((__VA_ARGS__) ? void(++passed) : void((++failed, std::cout << "FAILED line " << __LINE__ << ": " #__VA_ARGS__ "\n")))



static std::shared_ptr<Device> device(int now, int able, Kind kind = Kind::storage) {
    auto d = std::make_shared<Device>();
    d->name = L"Drive"; d->now = now; d->able = able; d->kind = kind;
    return d;
}
static Socket socket(bool usb3, std::shared_ptr<Device> d = nullptr, bool known = true) {
    Socket s;
    s.usb3 = usb3; s.known = known; s.device = std::move(d);
    return s;
}
static std::shared_ptr<Device> hub(int now, int able, std::vector<Socket> sockets) {
    auto d = device(now, able, Kind::hub);
    d->name = L"Hub"; d->sockets = std::move(sockets);
    return d;
}
static Computer computer(std::vector<Socket> sockets) { return {{L"Controller", std::move(sockets)}}; }
static bool has(const std::wstring& text, const wchar_t* part) { return text.find(part) != text.npos; }

static void descriptors() {
    // A USB 3.0 drive: USB 2 extension, then SuperSpeed with bit 3 for 5 Gbit/s.
    const Bytes five = {5, 0x0F, 22, 0, 2, 7, 0x10, 2, 2, 0, 0, 0, 10, 0x10, 3, 0, 0x0E, 0, 1, 10, 0xFF, 7};
    CHECK(ableFromBos(five) == 5000);
    // A USB 3.1 drive: the same plus a 10 Gbit/s lane, listed for both directions.
    const Bytes ten = {5, 0x0F, 42, 0, 3, 7, 0x10, 2, 2, 0, 0, 0, 10, 0x10, 3, 0, 0x0E, 0, 1, 10, 0xFF, 7,
                       20, 0x10, 0x0A, 0, 1, 0, 0, 0, 0, 0x11, 0, 0, 0x30, 0x40, 10, 0, 0xB0, 0x40, 10, 0};
    CHECK(ableFromBos(ten) == 10000);
    // A USB 2.1 device that only knows link power management.
    const Bytes two = {5, 0x0F, 12, 0, 1, 7, 0x10, 2, 2, 0, 0, 0};
    CHECK(ableFromBos(two) == 0);
    // Cut off at any byte, or lying about its length: no crash and never more than the truth.
    for (std::size_t n = 0; n < ten.size(); ++n) {
        const Bytes part(ten.begin(), ten.begin() + n);
        CHECK(ableFromBos(part) <= 10000);
    }
    for (std::size_t at = 0; at < ten.size(); ++at) for (const int v : {0, 1, 0x7F, 0xFF}) {
        Bytes bad = ten;
        bad[at] = static_cast<std::uint8_t>(v);
        ableFromBos(bad);
    }
    // A camera with a microphone, a keyboard, and a drive that also has buttons.
    const Bytes camera = {9, 2, 27, 0, 2, 1, 0, 0x80, 250, 9, 4, 0, 0, 1, 1, 1, 0, 0, 9, 4, 1, 0, 1, 0x0E, 1, 0, 0};
    CHECK(kindFromConfiguration(camera) == Kind::video);
    const Bytes keyboard = {9, 2, 18, 0, 1, 1, 0, 0xA0, 50, 9, 4, 0, 0, 1, 3, 1, 1, 0};
    CHECK(kindFromConfiguration(keyboard) == Kind::input);
    const Bytes drive = {9, 2, 27, 0, 2, 1, 0, 0x80, 250, 9, 4, 0, 0, 2, 8, 6, 0x50, 0, 9, 4, 1, 0, 1, 3, 0, 0, 0};
    CHECK(kindFromConfiguration(drive) == Kind::storage);
    CHECK(kindFromConfiguration({}) == Kind::other);
}

static void verdicts() {
    CHECK(judge(computer({socket(true, device(5000, 5000)), socket(false, device(480, 480)), socket(false, device(12, 12, Kind::input))})).empty());

    auto f = judge(computer({socket(true, device(480, 5000))}));
    CHECK(f.size() == 1 && f[0].cause == Cause::cable && has(f[0].todo, L"cable"));
    CHECK(has(f[0].cost, L"42 minutes") && has(f[0].cost, L"4 minutes"));

    f = judge(computer({socket(false, device(480, 10000)), socket(true), socket(true), socket(true, device(5000, 5000))}));
    CHECK(f.size() == 1 && f[0].cause == Cause::socket && has(f[0].todo, L"2 are free"));
    f = judge(computer({socket(false, device(480, 10000)), socket(true, device(5000, 5000))}));
    CHECK(has(f[0].todo, L"All of them are taken"));

    // Many desktop boards don't tell Windows which ports share a plug.
    f = judge(computer({socket(false, device(480, 5000), false)}));
    CHECK(f.size() == 1 && f[0].cause == Cause::socketOrCable && has(f[0].why, L"can't tell"));

    f = judge(computer({socket(true, hub(480, 480, {socket(false, device(480, 5000))}))}));
    CHECK(f.size() == 1 && f[0].cause == Cause::hub && has(f[0].why, L"Hub is a USB 2 hub"));

    // The drive is fine and its hub too, but the hub has a bad cable. Both are listed, and both point at that cable.
    f = judge(computer({socket(true, hub(480, 5000, {socket(true, device(480, 5000))}))}));
    CHECK(f.size() == 2 && f[0].cause == Cause::cable && f[1].cause == Cause::hubLink && f[1].todo == f[0].todo);

    f = judge(computer({socket(true, device(5000, 10000))}));
    CHECK(f.size() == 1 && f[0].cause == Cause::below10 && has(f[0].todo, L"marked 10"));
    // A 10 Gbit/s hub at 5 doesn't excuse a drive behind it that only gets USB 2.
    f = judge(computer({socket(true, hub(5000, 10000, {socket(true, device(480, 5000))}))}));
    CHECK(f.size() == 2 && f[1].cause == Cause::cable);

    f = judge(computer({socket(true, device(480, 5000, Kind::video))}));
    CHECK(f.size() == 1 && f[0].cost.empty());
    CHECK(freeUsb3(computer({socket(false, nullptr, false)})) == -1);
}

static Facts desktop() {
    std::ifstream file(HERE "/desktop.txt", std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return factsFromText(text.str());
}

static std::shared_ptr<DeviceFacts> fastDrive() {
    auto d = std::make_shared<DeviceFacts>();
    d->mbit = 480;
    d->isDisk = true;
    d->name = d->id = L"Drive";
    d->bos = {5, 0x0F, 22, 0, 2, 7, 0x10, 2, 2, 0, 0, 0, 10, 0x10, 3, 0, 0x0E, 0, 1, 10, 0xFF, 7};
    return d;
}

static PortFacts& port(std::vector<PortFacts>& ports, int number) {
    for (PortFacts& p : ports) if (p.number == number) return p;
    throw std::runtime_error("no such port");
}

static void realDesktop() {
    const Facts facts = desktop();
    CHECK(facts.size() == 1 && facts[0].ports.size() == 26);
    CHECK(factsToText(factsFromText(factsToText(facts))) == factsToText(facts));
    const Computer c = understand(facts);
    CHECK(judge(c).empty());
    // Three sockets on the computer and three behind the hub on its board. That hub is one hub, not two.
    CHECK(freeUsb3(c) == 6);
    int boardHubs = 0;
    for (const Socket& s : c[0].sockets) if (s.device && s.device->name == L"ASM107x") { ++boardHubs; CHECK(s.device->now == 5000 && s.device->sockets.size() == 4); }
    CHECK(boardHubs == 1);

    // Now a fast drive goes from socket to socket.
    const auto plugInto = [](auto&& choose) {
        Facts f = desktop();
        choose(f[0].ports).device = fastDrive();
        return judge(understand(f));
    };
    auto found = plugInto([](auto& p) -> PortFacts& { return port(p, 5); });
    CHECK(found.size() == 1 && found[0].cause == Cause::socket && has(found[0].todo, L"6 are free"));
    found = plugInto([](auto& p) -> PortFacts& { return port(p, 1); });
    CHECK(found.size() == 1 && found[0].cause == Cause::cable);
    found = plugInto([](auto& p) -> PortFacts& { return port(port(p, 9).device->ports, 1); });
    CHECK(found.size() == 1 && found[0].cause == Cause::cable);
    // The USB 2 hub on the board is a part of the computer. "Plug it into the computer" would be silly advice.
    found = plugInto([](auto& p) -> PortFacts& { return port(port(p, 8).device->ports, 1); });
    CHECK(found.size() == 1 && found[0].cause == Cause::socket);
    found = plugInto([](auto& p) -> PortFacts& { return port(port(p, 3).device->ports, 2); });
    CHECK(found.size() == 1 && found[0].cause == Cause::hub && has(found[0].todo, L"straight into the computer"));

    // The USB 3 half of the board's hub is gone. Then the other half really is held back.
    Facts broken = desktop();
    port(broken[0].ports, 25).device = nullptr;
    const Computer half = understand(broken);
    found = judge(half);
    CHECK(found.size() == 1 && found[0].device->name == L"ASM107x");
}

static void notifications() {
    Watcher w;
    CHECK(w.look(demoComputer(1)).empty());
    auto news = w.look(demoComputer(0));
    CHECK(news.size() == 1 && !news[0].good && news[0].title == L"Portable SSD runs at 480 Mbit/s and could do 10 Gbit/s");
    CHECK(w.look(demoComputer(0)).empty());
    CHECK(w.look(demoComputer(1)).empty());
    news = w.look(demoComputer(2));
    CHECK(news.size() == 1 && news[0].good && news[0].text == L"That is 21 times as fast as before.");
    CHECK(w.look(demoComputer(2)).empty());
    // What was slow before the program started is no news.
    CHECK(Watcher().look(demoComputer(0)).empty());
}

static void reports() {
    const std::string text = reportText(demoComputer()), json = reportJson(demoComputer());
    CHECK(text.find("Portable SSD (E:)") != text.npos && text.find("480 Mbit/s of 10 Gbit/s") != text.npos);
    CHECK(text.find("Portable SSD (E:) could be 21 times faster") != text.npos);
    int depth = 0;
    bool quoted = false, fine = true;
    for (std::size_t i = 0; i < json.size(); ++i) {
        if (json[i] == '"' && json[i - 1] != '\\') quoted = !quoted;
        if (!quoted && (json[i] == '{' || json[i] == '[')) ++depth;
        if (!quoted && (json[i] == '}' || json[i] == ']')) fine &= --depth >= 0;
    }
    CHECK(fine && depth == 0 && !quoted);
    CHECK(json.find("\"heldBackBy\":\"cable\"") != json.npos);
    CHECK(utf8(L"\x041A\x0430\x0431\x0435\x043B\x044C \xD83D\xDD0C") == "\xD0\x9A\xD0\xB0\xD0\xB1\xD0\xB5\xD0\xBB\xD1\x8C \xF0\x9F\x94\x8C");
    CHECK(speedText(20000) == L"20 Gbit/s" && speedText(1) == L"1.5 Mbit/s");
    CHECK(reportText({}).find("No USB devices") != std::string::npos);
}

int main() {
    descriptors();
    verdicts();
    realDesktop();
    notifications();
    reports();
    std::cout << passed << " checks passed, " << failed << " failed\n";
    return failed ? 1 : 0;
}
