// SPDX-License-Identifier: MIT
// Line-oriented bridge for testing the actual firmware protocol in a browser.
#include "user_banks.h"

#include <cassert>
#include <cstdio>
#include <cstring>

namespace Kanabot::Editor::Storage {
namespace {
BankData flash[UserBanks];
}
bool begin() { return true; }
Result read(unsigned bank, BankData &data) {
    data = flash[bank];
    return Result::Loaded;
}
bool save(unsigned bank, const BankData &data) {
    assert(valid(data));
    flash[bank] = data;
    return true;
}
}  // namespace Kanabot::Editor::Storage

static bool post(const Kanabot::Command &value) {
    Kanabot::apply(value);
    for (unsigned i = 0; i < Kanabot::SampleRate * 20 && Kanabot::playing(); ++i)
        Kanabot::render();
    return true;
}

int main() {
    using namespace Kanabot;
    Editor::begin();
    char line[Editor::ReplyBytes];
    while (std::fgets(line, sizeof(line), stdin)) {
        line[std::strcspn(line, "\r\n")] = 0;
        char reply[Editor::ReplyBytes];
        if (std::strcmp(line, "REBOOT") == 0) {
            Editor::disconnect();
            Editor::begin();
            std::strcpy(reply, "OK REBOOT");
        } else {
            Editor::command(line, reply, true, post);
        }
        std::puts(reply);
        std::fflush(stdout);
    }
}
