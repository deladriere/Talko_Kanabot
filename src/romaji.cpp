// SPDX-License-Identifier: MIT
#include "romaji.h"
#include "player.h"

#include <cstring>

namespace Kanabot {
namespace {

bool vowel(char c) { return c == 'A' || c == 'I' || c == 'U' || c == 'E' || c == 'O'; }
bool letter(char c) { return c >= 'A' && c <= 'Z'; }

struct Spelling {
    const char *alias;
    const char *kana;
};

constexpr Spelling Aliases[] = {
    {"SI", "SHI"}, {"TI", "CHI"}, {"TU", "TSU"}, {"HU", "FU"}, {"ZI", "JI"},
    {"SYA", "SHA"}, {"SYU", "SHU"}, {"SYO", "SHO"},
    {"TYA", "CHA"}, {"TYU", "CHU"}, {"TYO", "CHO"},
    {"JYA", "JA"}, {"JYU", "JU"}, {"JYO", "JO"},
    {"ZYA", "JA"}, {"ZYU", "JU"}, {"ZYO", "JO"},
};
constexpr uint8_t Nasal = 45; // NN in the upstream MIDI order.

}  // namespace

ParseResult parseRomaji(const char *text, Phrase &phrase) {
    phrase = {};
    char normalized[RomajiBytes + 1]{};
    const auto length = std::strlen(text);
    if (length > RomajiBytes)
        return {ParseError::Invalid, RomajiBytes};
    for (size_t i = 0; i < length; ++i) {
        const char c = text[i];
        normalized[i] = c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
    }

    bool hasSound = false;
    for (size_t at = 0; at < length;) {
        const char *part = normalized + at;
        const char first = part[0], second = part[1];
        if (first == ' ') {
            ++at;
            continue;
        }

        unsigned used = 1;
        uint8_t kana = NoLabel;
        if (first == ',' || first == '.' || first == '!' || first == '?') {
            if (!hasSound || phrase.kana[phrase.length - 1] == PauseKana) {
                ++at;
                continue;
            }
            kana = PauseKana;
        } else if (first == 'N' && second == '\'') {
            kana = Nasal;
            used = 2;
        } else if (first == 'N' && second == 'N') {
            kana = Nasal;
            used = vowel(part[2]) || part[2] == 'Y' ? 1 : 2;
        } else if (first == 'N' && !vowel(second) && second != 'Y') {
            kana = Nasal;
        } else if (letter(first) && !vowel(first) &&
                   (first == second || (first == 'T' && second == 'C'))) {
            kana = PauseKana;
        } else {
            used = 0;
            const char *alias = nullptr;
            for (const auto &entry : Aliases) {
                const auto n = std::strlen(entry.alias);
                if (n > used && std::strncmp(part, entry.alias, n) == 0) {
                    used = n;
                    alias = entry.kana;
                }
            }
            for (uint8_t index = 0; index < KanaCount; ++index) {
                const char *name = labelName(index);
                if (alias && std::strcmp(alias, name) == 0)
                    kana = index;
                if (name[0] != first)
                    continue;
                const auto n = std::strlen(name);
                if (n > used && std::strncmp(part, name, n) == 0) {
                    used = n;
                    kana = index;
                    alias = nullptr;
                }
            }
        }
        if (kana == NoLabel)
            return {ParseError::Invalid, at};
        if (phrase.length == MaxKana)
            return {ParseError::TooManyKana, at};
        phrase.kana[phrase.length++] = kana;
        hasSound |= kana != PauseKana;
        at += used;
    }
    if (!hasSound)
        return {ParseError::Invalid, 0};
    return {};
}

}  // namespace Kanabot
