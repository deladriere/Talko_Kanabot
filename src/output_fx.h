// SPDX-License-Identifier: MIT
#pragma once

#include "player.h"

#include <algorithm>

namespace Kanabot {

class OutputEffects {
public:
    void configure(Effect effect, unsigned amount) {
        if (effect_ == effect && amount_ == amount)
            return;
        if (effect_ != effect || amount == 0) {
            phase_ = 0;
            write_ = valid_ = clock_ = 0;
            sum_ = previousWet_ = nextWet_ = 0;
        }
        effect_ = effect;
        amount_ = amount;
        switch (effect) {
        case Effect::Dalek:
            increment_ = phaseIncrement(30 + amount * 1170 / 63, SampleRate);
            mix_ = std::min(256u, amount * 24);
            break;
        case Effect::Tremolo:
            increment_ = phaseIncrement(2 + amount * 498 / 63, SampleRate * 10);
            mix_ = std::min(256u, amount * 16);
            break;
        case Effect::Reverb:
            mix_ = amount * 115 / 63;
            decay_ = 38 + amount * 167 / 63;
            break;
        default:
            mix_ = 0;
            break;
        }
    }

    bool active() const { return mix_ != 0; }

    int process(int input) {
        if (effect_ == Effect::Reverb)
            return reverb(input);
        const int sinusoid = Sine[phase_ >> 24];
        phase_ += increment_;
        const int carrier = effect_ == Effect::Dalek ? sinusoid : (32768 + sinusoid) >> 1;
        return mix(input, (input * carrier) >> 15);
    }

private:
    static constexpr unsigned DelaySize = 4096, DelayMask = DelaySize - 1;
    static constexpr unsigned Divide = SampleRate / 8000;
    static constexpr int16_t Sine[] = {
        0, 804, 1608, 2410, 3212, 4011, 4808, 5602, 6393, 7179, 7962, 8739,
        9512, 10278, 11039, 11793, 12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
        18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594, 23170, 23731, 24279, 24811,
        25329, 25832, 26319, 26790, 27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
        30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971, 32137, 32285, 32412, 32521,
        32609, 32678, 32728, 32757, 32767, 32757, 32728, 32678, 32609, 32521, 32412, 32285,
        32137, 31971, 31785, 31580, 31356, 31113, 30852, 30571, 30273, 29956, 29621, 29268,
        28898, 28510, 28105, 27683, 27245, 26790, 26319, 25832, 25329, 24811, 24279, 23731,
        23170, 22594, 22005, 21403, 20787, 20159, 19519, 18868, 18204, 17530, 16846, 16151,
        15446, 14732, 14010, 13279, 12539, 11793, 11039, 10278, 9512, 8739, 7962, 7179,
        6393, 5602, 4808, 4011, 3212, 2410, 1608, 804, 0, -804, -1608, -2410,
        -3212, -4011, -4808, -5602, -6393, -7179, -7962, -8739, -9512, -10278, -11039, -11793,
        -12539, -13279, -14010, -14732, -15446, -16151, -16846, -17530, -18204, -18868, -19519, -20159,
        -20787, -21403, -22005, -22594, -23170, -23731, -24279, -24811, -25329, -25832, -26319, -26790,
        -27245, -27683, -28105, -28510, -28898, -29268, -29621, -29956, -30273, -30571, -30852, -31113,
        -31356, -31580, -31785, -31971, -32137, -32285, -32412, -32521, -32609, -32678, -32728, -32757,
        -32767, -32757, -32728, -32678, -32609, -32521, -32412, -32285, -32137, -31971, -31785, -31580,
        -31356, -31113, -30852, -30571, -30273, -29956, -29621, -29268, -28898, -28510, -28105, -27683,
        -27245, -26790, -26319, -25832, -25329, -24811, -24279, -23731, -23170, -22594, -22005, -21403,
        -20787, -20159, -19519, -18868, -18204, -17530, -16846, -16151, -15446, -14732, -14010, -13279,
        -12539, -11793, -11039, -10278, -9512, -8739, -7962, -7179, -6393, -5602, -4808, -4011,
        -3212, -2410, -1608, -804,
    };

    static uint32_t phaseIncrement(unsigned frequency, unsigned rate) {
        return (uint64_t(frequency) << 32) / rate;
    }

    int mix(int dry, int wet) const {
        return dry + (((wet - dry) * int(mix_)) >> 8);
    }

    int tap(unsigned delay) const {
        return valid_ >= delay ? delay_[(write_ - delay) & DelayMask] : 0;
    }

    int reverb(int dry) {
        sum_ += dry;
        if (++clock_ == Divide) {
            const int taps = (154 * tap(640) + 102 * tap(1280) + 77 * tap(2560)) >> 8;
            previousWet_ = nextWet_;
            nextWet_ = std::clamp((taps * int(decay_)) >> 8, -32768, 32767);
            delay_[write_] = std::clamp(sum_ / int(Divide) + nextWet_ / 3, -32768, 32767);
            write_ = (write_ + 1) & DelayMask;
            if (valid_ < 2560)
                ++valid_;
            clock_ = 0;
            sum_ = 0;
        }
        const int wet = previousWet_ + (nextWet_ - previousWet_) * int(clock_) / int(Divide);
        return mix(dry, wet);
    }

    int16_t delay_[DelaySize]{};
    Effect effect_ = Effect::Rise;
    unsigned amount_ = 0, mix_ = 0, decay_ = 0, write_ = 0, valid_ = 0, clock_ = 0;
    uint32_t phase_ = 0, increment_ = 0;
    int sum_ = 0, previousWet_ = 0, nextWet_ = 0;
};

}  // namespace Kanabot
