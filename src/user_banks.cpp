// SPDX-License-Identifier: MIT
#include "user_banks.h"
#include "version.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace Kanabot::Editor {
namespace {

BankData saved[UserBanks], draft;
Phrase phrases[UserBanks][UserSlots];
bool mounted = false, bankValid[UserBanks];
int draftBank = -1;
uint16_t draftSlots = 0;
constexpr unsigned AllSlots = (1u << UserSlots) - 1;

void cache(unsigned bank) {
    for (unsigned i = 0; i < UserSlots; ++i) {
        auto &phrase = phrases[bank][i];
        const char *text = saved[bank].text[i];
        phrase = {};
        if (*text && parseRomaji(text, phrase).error != ParseError::None)
            phrase = {};
    }
}

int bankNumber(const char *text) {
    if (!text || text[0] != 'U' || text[1] < '1' || text[1] > '0' + UserBanks || text[2])
        return -1;
    return text[1] - '1';
}

int slotNumber(const char *text) {
    if (!text || std::strlen(text) > 2 || text[0] < '1' || text[0] > '9')
        return -1;
    char *end;
    const auto position = std::strtol(text, &end, 10);
    return !*end && position >= 1 && position <= UserSlots ? int(position - 1) : -1;
}

int unhex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool decode(const char *encoded, char (&text)[RomajiBytes + 1]) {
    if (!encoded)
        return false;
    if (std::strcmp(encoded, "-") == 0)
        return true;
    const size_t size = std::strlen(encoded);
    if (!size || size % 2 || size > 2 * RomajiBytes)
        return false;
    for (size_t i = 0; i < size; i += 2) {
        const int hi = unhex(encoded[i]), lo = unhex(encoded[i + 1]);
        if (hi < 0 || lo < 0)
            return false;
        const int c = 16 * hi + lo;
        if (c < 32 || c > 126)
            return false;
        text[i / 2] = char(c);
    }
    return true;
}

void encode(const char *text, char *out) {
    if (!*text) {
        std::strcpy(out, "-");
        return;
    }
    constexpr char Hex[] = "0123456789abcdef";
    for (; *text; ++text) {
        *out++ = Hex[uint8_t(*text) >> 4];
        *out++ = Hex[uint8_t(*text) & 15];
    }
    *out = 0;
}

bool parse(const char *text, Phrase &phrase, char *reply) {
    if (!*text)
        return true;
    const auto result = parseRomaji(text, phrase);
    if (result.error == ParseError::None)
        return true;
    if (result.error == ParseError::TooManyKana)
        std::strcpy(reply, "ERR PHRASE_LENGTH");
    else
        std::snprintf(reply, ReplyBytes, "ERR ROMAJI %u", unsigned(result.position + 1));
    return false;
}

void spell(const Phrase &phrase, char *reply) {
    std::strcpy(reply, "OK KANA");
    for (unsigned i = 0; i < phrase.length; ++i) {
        std::strcat(reply, " ");
        std::strcat(reply, phrase.kana[i] == PauseKana ? "/" : labelName(phrase.kana[i]));
    }
}

}  // namespace

void begin() {
    mounted = Storage::begin();
    if (!mounted)
        return;
    for (unsigned i = 0; i < UserBanks; ++i) {
        bankValid[i] = Storage::read(i, saved[i]) != Storage::Result::Failed;
        if (bankValid[i])
            cache(i);
    }
}

void disconnect() {
    draftBank = -1;
    draftSlots = 0;
}

const Phrase &slot(unsigned bank, unsigned position) {
    return phrases[bank][position];
}

bool valid(const BankData &bank) {
    for (const auto &text : bank.text) {
        if (!std::memchr(text, '\0', sizeof(text)))
            return false;
        Phrase phrase;
        if (*text && parseRomaji(text, phrase).error != ParseError::None)
            return false;
    }
    return true;
}

void command(char *line, char (&reply)[ReplyBytes], bool audioIdle,
             bool (*post)(const Command &)) {
    char *cursor = nullptr;
    const char *verb = strtok_r(line, " ", &cursor);
    const char *arg = strtok_r(nullptr, " ", &cursor);
    const char *second = strtok_r(nullptr, " ", &cursor);
    const char *third = strtok_r(nullptr, " ", &cursor);
    if (!verb || strtok_r(nullptr, " ", &cursor)) {
        std::strcpy(reply, "ERR COMMAND");
        return;
    }
    if (!std::strcmp(verb, "INFO") && !arg) {
        std::snprintf(reply, ReplyBytes, "OK INFO %u.%u %s", unsigned(VersionMajor),
                      unsigned(VersionMinor), mounted ? "READY" : "READONLY");
        return;
    }
    if (!std::strcmp(verb, "STOP") && !arg) {
        std::strcpy(reply, post({CommandType::StopAll}) ? "OK STOP" : "ERR BUSY");
        return;
    }
    const bool preview = !std::strcmp(verb, "PREVIEW");
    if (preview || !std::strcmp(verb, "CHECK")) {
        char text[RomajiBytes + 1]{};
        Command play{CommandType::Play};
        if (second || !decode(arg, text) || !*text) {
            std::strcpy(reply, "ERR TEXT");
        } else if (parse(text, play.phrase, reply)) {
            if (preview && !post(play))
                std::strcpy(reply, "ERR BUSY");
            else
                spell(play.phrase, reply);
        }
        return;
    }

    const auto bank = bankNumber(arg);
    const auto position = slotNumber(second);
    if (bank < 0) {
        std::strcpy(reply, "ERR BANK");
    } else if (!mounted || !bankValid[bank]) {
        std::strcpy(reply, "ERR STORAGE");
    } else if (!std::strcmp(verb, "READ") && position >= 0 && !third) {
        std::strcpy(reply, "OK SLOT ");
        encode(saved[bank].text[position], reply + 8);
    } else if (!std::strcmp(verb, "BEGIN") && !second) {
        draft = {};
        draftSlots = 0;
        draftBank = bank;
        std::strcpy(reply, "OK BEGIN");
    } else if (!std::strcmp(verb, "PUT") && position >= 0 && draftBank == bank) {
        char text[RomajiBytes + 1]{};
        Phrase phrase;
        if (!decode(third, text))
            std::strcpy(reply, "ERR TEXT");
        else if (parse(text, phrase, reply)) {
            std::memcpy(draft.text[position], text, sizeof(text));
            draftSlots |= 1u << position;
            std::strcpy(reply, "OK PUT");
        }
    } else if (!std::strcmp(verb, "SAVE") && !second && draftBank == bank) {
        if (draftSlots != AllSlots)
            std::strcpy(reply, "ERR INCOMPLETE");
        else if (!audioIdle)
            std::strcpy(reply, "ERR BUSY");
        else if (!Storage::save(bank, draft))
            std::strcpy(reply, "ERR STORAGE");
        else {
            saved[bank] = draft;
            cache(bank);
            disconnect();
            std::strcpy(reply, "OK SAVE");
        }
    } else {
        std::strcpy(reply, "ERR COMMAND");
    }
}

}  // namespace Kanabot::Editor
