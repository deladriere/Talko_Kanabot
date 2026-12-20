// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <cstdint>

namespace Kanabot {

constexpr size_t RomajiBytes = 96;
constexpr uint8_t MaxKana = 32;
constexpr uint8_t PauseKana = 253;

struct Phrase {
    uint8_t length = 0;
    uint8_t kana[MaxKana]{};
};

enum class ParseError : uint8_t { None, Invalid, TooManyKana };

struct ParseResult {
    ParseError error = ParseError::None;
    size_t position = 0;
};

ParseResult parseRomaji(const char *text, Phrase &phrase);

}  // namespace Kanabot
