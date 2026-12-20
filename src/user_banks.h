// SPDX-License-Identifier: MIT
#pragma once

#include "panel.h"
#include "player.h"

namespace Kanabot::Editor {

constexpr size_t ReplyBytes = 224;
constexpr char Prefix[] = "KANA ";
struct BankData {
    char text[UserSlots][RomajiBytes + 1]{};
};

void begin();
void disconnect();
const Phrase &slot(unsigned bank, unsigned position);
void command(char *line, char (&reply)[ReplyBytes], bool audioIdle,
             bool (*post)(const Command &));
bool valid(const BankData &bank);

namespace Storage {
enum class Result { Empty, Loaded, Failed };
bool begin();
Result read(unsigned bank, BankData &data);
bool save(unsigned bank, const BankData &data);
}  // namespace Storage

}  // namespace Kanabot::Editor
