// usb-list: the same answers in the terminal.
#include "report.h"
#include <cstring>
#include <iostream>

int main(int argc, char** argv) {
    bool json = false, demo = false, raw = false;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--json")) json = true;
        else if (!std::strcmp(argv[i], "--demo")) demo = true;
        else if (!std::strcmp(argv[i], "--raw")) raw = true;
        else {
            const bool version = !std::strcmp(argv[i], "--version");
            std::cout << (version ? "usb-list " APP_VERSION "\n" : "usb-list [--json | --raw] [--demo]\n\n"
                "Shows what is plugged in, how fast it is connected and how fast it could be.\n"
                "Exit code 1 means that something is held back.\n\n"
                "  --json   the same for other programs\n"
                "  --raw    what Windows says, without serial numbers. Send this if an answer is wrong.\n"
                "  --demo   a made-up computer\n");
            return version || !std::strcmp(argv[i], "--help") ? 0 : 2;
        }
    }
    if (raw) {
        std::cout << factsToText(readFacts());
        return 0;
    }
    const Computer computer = demo ? demoComputer() : understand(readFacts());
    std::cout << (json ? reportJson(computer) : reportText(computer));
    return judge(computer).empty() ? 0 : 1;
}
