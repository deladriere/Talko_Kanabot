// SPDX-License-Identifier: MIT
#pragma once

#include "romaji.h"

#include <cstdint>

namespace Kanabot {

#ifdef KANABOT_HALF_RATE
constexpr unsigned SampleRate = 24000;
#else
constexpr unsigned SampleRate = 48000;
#endif
constexpr uint8_t KanaCount = 104;
constexpr uint8_t NoLabel = 255;
constexpr uint8_t StopLabel = 254;
constexpr uint8_t StartupLabels = KanaCount;

enum class Mode : uint8_t { Speech, Gate, Queue };
enum class CommandType : uint8_t { Play, GateOff, ClearQueue, StopAll, PanelTrigger };
enum class Mouth : uint8_t { Closed, A, I, U, E, O, N };
enum class Effect : uint8_t { Rise, Accent, Stretch, Dalek, Reverb, Growl, Chord, Tremolo, Bend, Count };

constexpr bool wideEffectAmount(Effect effect) {
    return effect != Effect::Rise && effect != Effect::Stretch;
}

struct Controls {
    uint16_t speed = 256;
    uint16_t pitch = 256;
    uint8_t amount = 0;
    bool stutter = false;
    Effect effect = Effect::Rise;
};

struct Command {
    CommandType type;
    uint8_t kana = 0;
    Mode mode = Mode::Speech;
    uint8_t velocity = 127;
    uint8_t label = NoLabel;
    bool continuation = false;
    Phrase phrase{};
};

struct Sample {
    float audio;
    uint8_t label;
    Mouth mouth;
};

void configure(const Controls &controls);
void apply(const Command &command);
Sample render();
bool playing();
const char *labelName(uint8_t label);
const char *mouthCode(Mouth mouth);

}  // namespace Kanabot
