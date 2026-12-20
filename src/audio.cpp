// SPDX-License-Identifier: MIT
#include "audio.h"
#include "output_fx.h"

#include <Arduino.h>
#include <atomic>
#include <hardware/clocks.h>
#include <hardware/irq.h>
#include <hardware/pwm.h>

namespace Kanabot {
namespace {

constexpr uint AudioPin = 1;
constexpr uint CarrierCycles = 96000 / SampleRate;
constexpr uint RingSize = 2 * BlockFrames;
constexpr uint RingMask = RingSize - 1;
static_assert((RingSize & RingMask) == 0);

template<typename T, size_t Size>
class Mailbox {
public:
    bool push(T item) {
        const auto write = write_.load(std::memory_order_relaxed);
        if (write - read_.load(std::memory_order_acquire) == Size)
            return false;
        items_[write % Size] = item;
        write_.store(write + 1, std::memory_order_release);
        return true;
    }

    bool empty() const {
        return read_.load(std::memory_order_acquire) == write_.load(std::memory_order_acquire);
    }

    bool pop(T &item) {
        const auto read = read_.load(std::memory_order_relaxed);
        if (read == write_.load(std::memory_order_acquire))
            return false;
        item = items_[read % Size];
        read_.store(read + 1, std::memory_order_release);
        return true;
    }

private:
    T items_[Size];
    std::atomic<uint32_t> read_{0}, write_{0};
};

struct Output {
    uint16_t duty;
    uint8_t label;
    Mouth mouth;
};

Mailbox<Command, 32> commands;
Mailbox<uint8_t, 64> labels;
Output ring[RingSize];
std::atomic<uint32_t> readIndex{0}, writeIndex{0};
constexpr unsigned PitchShift = 11, AmountShift = 21, EffectShift = 27, StutterShift = 31;
static_assert(unsigned(Effect::Count) <= 16);
std::atomic<uint32_t> controlWord{256 | (256 << PitchShift)};
std::atomic<uint32_t> peakUs{0}, lateBlocks{0}, underruns{0}, droppedLabels{0};
std::atomic<uint32_t> currentMouth{0};
std::atomic<bool> ready{false}, rendering{false}, sounding{false};
uint audioSlice, audioChannel, pwmPeriod, carrierPhase;
bool primed = false;
OutputEffects outputEffects;

void __isr __not_in_flash_func(outputInterrupt)() {
    pwm_clear_irq(audioSlice);
    if (++carrierPhase != CarrierCycles)
        return;
    carrierPhase = 0;
    const auto read = readIndex.load(std::memory_order_relaxed);
    const auto available = writeIndex.load(std::memory_order_acquire) - read;
    if (!primed)
        primed = available == RingSize;
    if (!primed || !available) {
        pwm_set_chan_level(audioSlice, audioChannel, pwmPeriod / 2);
        if (primed)
            underruns.store(underruns.load(std::memory_order_relaxed) + 1,
                            std::memory_order_relaxed);
        return;
    }
    const auto output = ring[read & RingMask];
    pwm_set_chan_level(audioSlice, audioChannel, output.duty);
    if (unsigned(output.mouth) != currentMouth.load(std::memory_order_relaxed))
        currentMouth.store(unsigned(output.mouth), std::memory_order_relaxed);
    if (output.label != NoLabel) {
        if (!labels.push(output.label))
            droppedLabels.store(droppedLabels.load(std::memory_order_relaxed) + 1,
                                std::memory_order_relaxed);
        sounding.store(output.label != StopLabel, std::memory_order_relaxed);
    }
    readIndex.store(read + 1, std::memory_order_release);
}

}  // namespace

void setupAudio() {
    audioSlice = pwm_gpio_to_slice_num(AudioPin);
    audioChannel = pwm_gpio_to_channel(AudioPin);
    constexpr uint carrier = SampleRate * CarrierCycles;
    pwmPeriod = (clock_get_hz(clk_sys) + carrier / 2) / carrier;
    auto config = pwm_get_default_config();
    pwm_config_set_wrap(&config, pwmPeriod - 1);
    pwm_init(audioSlice, &config, false);
    pwm_set_chan_level(audioSlice, audioChannel, pwmPeriod / 2);
    gpio_set_function(AudioPin, GPIO_FUNC_PWM);
    pwm_clear_irq(audioSlice);
    irq_set_exclusive_handler(PWM_IRQ_WRAP, outputInterrupt);
    irq_set_priority(PWM_IRQ_WRAP, PICO_HIGHEST_IRQ_PRIORITY);
    pwm_set_irq_enabled(audioSlice, true);
    irq_set_enabled(PWM_IRQ_WRAP, true);
    pwm_set_enabled(audioSlice, true);
    ready.store(true, std::memory_order_release);
}

void publishControls(const Controls &controls) {
    controlWord.store(controls.speed | (uint32_t(controls.pitch) << PitchShift) |
        (uint32_t(controls.amount) << AmountShift) | (uint32_t(controls.effect) << EffectShift) |
        (uint32_t(controls.stutter) << StutterShift),
        std::memory_order_relaxed);
}

bool send(const Command &command) { return commands.push(command); }
bool takeLabel(uint8_t &label) { return labels.pop(label); }
Mouth outputMouth() { return Mouth(currentMouth.load(std::memory_order_relaxed)); }
bool audioBusy() {
    return !commands.empty() || rendering.load(std::memory_order_acquire) ||
           sounding.load(std::memory_order_relaxed);
}

AudioStats audioStats() {
    return {peakUs.load(), lateBlocks.load(), underruns.load(), droppedLabels.load()};
}

void waitForAudio() {
    while (!ready.load(std::memory_order_acquire))
        tight_loop_contents();
}

void renderBlock() {
    const auto write = writeIndex.load(std::memory_order_relaxed);
    const auto read = readIndex.load(std::memory_order_acquire);
    if (write - read > RingSize - BlockFrames) {
        tight_loop_contents();
        return;
    }
    const auto start = micros();
    const auto packed = controlWord.load(std::memory_order_relaxed);
    const Controls settings{uint16_t(packed & 2047), uint16_t((packed >> PitchShift) & 1023),
                            uint8_t((packed >> AmountShift) & 63), bool(packed >> StutterShift),
                            Effect((packed >> EffectShift) & 15)};
    configure(settings);
    outputEffects.configure(settings.effect, settings.amount);
    if (!commands.empty()) {
        rendering.store(true, std::memory_order_release);
        Command command;
        for (unsigned i = 0; i < 32 && commands.pop(command); ++i)
            apply(command);
    }
    const float midpoint = pwmPeriod * .5f;
    const bool outputFx = outputEffects.active();
    for (uint i = 0; i < BlockFrames; ++i) {
        const auto sample = render();
        const auto duty = outputFx ?
            uint16_t(((32768 + outputEffects.process(int(sample.audio * 32767))) * pwmPeriod) >> 16) :
            uint16_t((1.0f + sample.audio) * midpoint);
        ring[(write + i) & RingMask] = {duty, sample.label, sample.mouth};
    }
    rendering.store(playing(), std::memory_order_release);
    writeIndex.store(write + BlockFrames, std::memory_order_release);
    const auto elapsed = micros() - start;
    if (elapsed > peakUs.load(std::memory_order_relaxed))
        peakUs.store(elapsed, std::memory_order_relaxed);
    if (elapsed > BlockBudgetUs)
        lateBlocks.store(lateBlocks.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
}

}  // namespace Kanabot

bool core1_separate_stack = true;
void setup1() { Kanabot::waitForAudio(); }
void loop1() { Kanabot::renderBlock(); }
