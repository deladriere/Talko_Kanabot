// SPDX-License-Identifier: MIT
#pragma once

#include "player.h"

namespace Kanabot {

constexpr unsigned BlockFrames = 128;
constexpr unsigned BlockBudgetUs = BlockFrames * 1000000 / SampleRate;

struct AudioStats {
    uint32_t peakUs;
    uint32_t lateBlocks;
    uint32_t underruns;
    uint32_t droppedLabels;
};

void setupAudio();
void publishControls(const Controls &controls);
bool send(const Command &command);
bool takeLabel(uint8_t &label);
Mouth outputMouth();
bool audioBusy();
AudioStats audioStats();

}  // namespace Kanabot
