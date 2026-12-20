// SPDX-License-Identifier: MIT
#pragma once

#include "player.h"

#include <cmath>
#include <cstdint>

namespace Kanabot {

constexpr uint8_t FactoryBanks = 9, UserBanks = 5, UserSlots = 10;
constexpr uint8_t BankCount = FactoryBanks + UserBanks;
constexpr uint8_t FactoryKana[] = {
    0, 1, 2, 3, 4,        // Vowels
    5, 6, 7, 8, 9,        // K
    10, 11, 12, 13, 14,   // S
    15, 16, 17, 18, 19,   // T
    20, 21, 22, 23, 24,   // N
    25, 26, 27, 28, 29,   // H
    30, 31, 32, 33, 34,   // M
    38, 39, 40, 41, 42,   // R
    35, 36, 37, 43, 44, 45, // Y / W / NN
};

inline uint8_t selectKana(uint8_t bank, unsigned pot) {
    const unsigned size = bank == FactoryBanks - 1 ? 6 : 5;
    return FactoryKana[bank * 5 + pot * size / 4096];
}

inline uint8_t selectUserSlot(unsigned pot) {
    return pot * UserSlots / 4096;
}

// Talko 2 1.4 timing keeps the digit visible while the encoder is moving.
class UserDisplay {
public:
    void hide() { digit_ = 0; }
    bool prefix(uint32_t now, uint8_t digit, uint32_t clicks) {
        if (digit != digit_ || clicks != clicks_) {
            entering_ = digit_ == 0;
            digit_ = digit;
            clicks_ = clicks;
            since_ = now;
        }
        const uint32_t elapsed = now - since_;
        if (elapsed < 1000)
            return entering_ && elapsed < 100;
        return (elapsed - 1000) % 1500 < 300;
    }

private:
    uint32_t since_ = 0, clicks_ = 0;
    uint8_t digit_ = 0;
    bool entering_ = false;
};

inline uint16_t potScale(int value, unsigned lowerOctaves, unsigned upperOctaves) {
    constexpr int center = 2048, dead = 60;
    const int offset = value - center;
    if (offset >= -dead && offset <= dead)
        return 256;
    const float exponent = offset > 0 ?
        float(offset - dead) * upperOctaves / (4095 - center - dead) :
        float(offset + dead) * lowerOctaves / (center - dead);
    return uint16_t(256 * std::exp2(exponent) + .5f);
}

struct Encoder {
    uint8_t last = 0;
    int8_t transitions = 0;

    int edge(uint8_t next) {
        constexpr int8_t steps[] = {
            0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0,
        };
        const int8_t movement = steps[(last << 2) | next];
        if (!movement && last != next)
            transitions = 0;
        last = next;
        transitions += movement;
        if (transitions == 4 || transitions == -4) {
            const int direction = transitions / 4;
            transitions = 0;
            return direction;
        }
        return 0;
    }
};

inline uint8_t stepBank(uint8_t bank, int direction) {
    const int next = bank + direction;
    return next >= 0 && next < BankCount ? next : bank;
}

inline Effect stepEffect(Effect effect, int direction) {
    const int next = int(effect) + direction;
    return next >= 0 && next < int(Effect::Count) ? Effect(next) : effect;
}

inline uint8_t effectAmount(int pot, Effect effect) {
    constexpr int dead = 96, range = 4095 - dead;
    const int maximum = wideEffectAmount(effect) ? 63 : 12;
    return pot <= dead ? 0 : (maximum * (pot - dead) + range / 2) / range;
}

}  // namespace Kanabot
