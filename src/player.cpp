// SPDX-License-Identifier: MIT
#include "player.h"

#include "kanabot/gains.h"
#include "kanabot/voice.h"

#include <algorithm>
#include <cstring>

namespace Kanabot {
namespace {

constexpr uint8_t QueueSize = 16;
constexpr float OutputGain = 2.0196332f; // Kanabot drumlogue output gain.
static_assert(sizeof(words) / sizeof(words[0]) == KanaCount);
static_assert(sizeof(names) / sizeof(names[0]) == KanaCount);
static_assert(sizeof(gains) / sizeof(gains[0]) == KanaCount);

class RecordedGlitch {
public:
    void clear(uint8_t velocity) {
        stop();
        written_ = audibleEnd_ = sliceCount_ = 0;
        audibleFloor_ = std::max(1, 800 * int(velocity) / 127);
        quietShift_ = 0;
        for (unsigned level = velocity; level < 64; level *= 2)
            ++quietShift_;
    }

    void beginKana(uint8_t label) {
        slices_[sliceCount_++] = {written_, label};
        grainActive_ = false;
    }

    int record(float audio, Mouth mouth) {
        const int16_t pcm = audio * 32767;
        const unsigned index = written_++ & Mask;
        history_[index] = pcm;
        auto &marker = markers_[index / MarkerFrames];
        if (index % MarkerFrames == 0)
            marker = {mouth, false};
        if (pcm > audibleFloor_ || pcm < -audibleFloor_) {
            audibleEnd_ = written_;
            marker.audible = true;
            if (mouth != Mouth::Closed)
                marker.mouth = mouth;
        }
        return pcm;
    }

    float live(float clean, int pcm) {
        const unsigned start = slices_[sliceCount_ - 1].start;
        const unsigned age = written_ - start;
        if (age <= Lead)
            return clean;
        constexpr unsigned lookback = 220 * FramesPerMs;
        const unsigned first = age > lookback ? written_ - lookback : start;
        return process(pcm, age, first, written_) * (1.0f / 32767);
    }

    bool startReplay() {
        const unsigned oldest = written_ > Size ? written_ - Size : 0;
        if (!sliceCount_ || audibleEnd_ <= oldest || audibleEnd_ - oldest < 24 * FramesPerMs)
            return false;
        replayHead_ = 0;
        while (replayHead_ + 1 < sliceCount_ && slices_[replayHead_].start < oldest)
            ++replayHead_;
        replayStart_ = std::max(oldest, slices_[replayHead_].start);
        if (replayStart_ >= audibleEnd_)
            return false;
        replay_ = true;
        replayGap_ = 0;
        rewindReplay();
        return true;
    }

    Sample renderReplay() {
        if (replayGap_) {
            const uint8_t label = replayGap_ == ReplayGap ? StopLabel : NoLabel;
            if (!--replayGap_)
                rewindReplay();
            return {0, label, Mouth::Closed};
        }
        const auto &slice = slices_[replaySlice_];
        const bool last = replaySlice_ + 1 == sliceCount_;
        const unsigned end = last ? written_ : slices_[replaySlice_ + 1].start;
        const unsigned start = std::max(slice.start, replayStart_);
        const unsigned index = replayCursor_ & Mask;
        const uint8_t label = emitLabel_ ? slice.label : NoLabel;
        emitLabel_ = false;
        const Mouth mouth = slice.label == NoLabel ? Mouth::Closed : markers_[index / MarkerFrames].mouth;
        int audio = history_[index];
        if (slice.label != NoLabel)
            audio = process(audio, replayCursor_ - start, start, end, end - replayCursor_);
        if (last)
            audio = audio * int(std::min(end - replayCursor_, BlendFrames)) / int(BlendFrames);
        if (++replayCursor_ == end) {
            if (last) {
                replayGap_ = ReplayGap;
            } else {
                ++replaySlice_;
                emitLabel_ = true;
                grainActive_ = false;
            }
        }
        return {audio * (1.0f / 32767), label, mouth};
    }

    void stop() { replay_ = grainActive_ = false; }
    bool active() const { return replay_; }
    bool engaged() const { return replay_ || grainActive_; }

    void controls(const Controls &next) {
        speed_ = next.speed;
        pitch_ = next.pitch;
        const bool chord = next.effect == Effect::Chord;
        if (chord != chord_) {
            chord_ = chord;
            grainActive_ = false;
        }
        const unsigned grit = wideEffectAmount(next.effect) ? next.amount * 12u / 63u : next.amount;
        hold_ = chord_ ? 1 : 1 + grit / 6;
        drop_ = chord_ ? 5 : 7 + grit / 4;
        updateStep();
    }

private:
    struct Marker {
        Mouth mouth;
        bool audible;
    };
    struct Slice {
        unsigned start;
        uint8_t label;
    };
    static constexpr int Rates[] = {144, 192, 256, 384, 512, 640, 768, 1024};
    static constexpr unsigned Size = 65536, Mask = Size - 1, MarkerFrames = 32;
    static constexpr unsigned FramesPerMs = SampleRate / 1000;
    static constexpr unsigned TicksPerMs = FramesPerMs * 256, Ramp = TicksPerMs * 3;
    static constexpr unsigned WetDivider = SampleRate / 8000;
    static constexpr unsigned Lead = 42 * FramesPerMs, BlendFrames = 9 * FramesPerMs;
    static constexpr unsigned ReplayGap = 85 * FramesPerMs;

    void rewindReplay() {
        replaySlice_ = replayHead_;
        replayCursor_ = replayStart_;
        emitLabel_ = true;
        grainActive_ = false;
    }

    unsigned randomBelow(unsigned limit) {
        random_ ^= random_ << 13;
        random_ ^= random_ >> 17;
        random_ ^= random_ << 5;
        return ((random_ & 65535u) * limit) >> 16;
    }

    void updateStep() {
        // The chord in history already includes the pitch of the original speech.
        step_ = chord_ ? 256 : rate_ * pitch_ / 256;
    }

    void jumpToSource() {
        const unsigned frames = span_ >> 8;
        unsigned offset = randomBelow(frames);
        for (unsigned attempt = 0; attempt < 6; ++attempt) {
            if (markers_[((first_ + offset) & Mask) / MarkerFrames].audible)
                break;
            offset = randomBelow(frames);
        }
        phase_ = offset << 8;
    }

    void startGrain(unsigned first, unsigned end) {
        first_ = first;
        span_ = (end - first) << 8;
        if (chord_) {
            onMs_ = 88;
            gapMs_ = 37;
            carrierStep_ = 0;
            jump_ = 0;
        } else {
            rate_ = Rates[randomBelow(8)];
            onMs_ = 21 + randomBelow(48);
            gapMs_ = 6 + randomBelow(16);
            carrierStep_ = randomBelow(9);
            jump_ = randomBelow(3) == 0 ? (onMs_ / 2) * TicksPerMs : 0;
        }
        jumpToSource();
        updateStep();
        time_ = holdLeft_ = carrier_ = 0;
        jumped_ = false;
        grainActive_ = true;
    }

    int process(int clean, unsigned age, unsigned first, unsigned end,
                unsigned remaining = BlendFrames) {
        if (age <= Lead)
            return clean;
        if (!grainActive_) {
            wetStartAge_ = age;
            samplesToWet_ = 0;
        }
        // The chopped copy runs at 8 kHz. Keep the clean voice at full rate.
        if (!samplesToWet_) {
            updateWet(age, first, end, remaining);
            samplesToWet_ = WetDivider;
        }
        --samplesToWet_;
        return clean + ((int(blend_) * (wet_ - clean)) >> 8);
    }

    void updateWet(unsigned age, unsigned first, unsigned end, unsigned remaining) {
        if (!grainActive_ || time_ >= (onMs_ + gapMs_) * TicksPerMs)
            startGrain(first, end);
        const unsigned on = onMs_ * TicksPerMs;
        wet_ = 0;
        if (time_ < on) {
            if (jump_ && !jumped_ && time_ >= jump_) {
                jumpToSource();
                jumped_ = true;
                holdLeft_ = 0;
            }
            if (!holdLeft_) {
                const int raw = history_[(first_ + (phase_ >> 8)) & Mask];
                const unsigned shift = std::max(drop_, quietShift_) - quietShift_;
                const int unit = 1 << shift;
                sample_ = ((raw + unit / 2) >> shift) * unit;
                holdLeft_ = hold_;
            }
            --holdLeft_;
            carrier_ += carrierStep_ * WetDivider;
            const int signal = (carrier_ & 256u) ? -sample_ : sample_;
            unsigned edge = std::min({time_, on - time_, Ramp});
            if (jump_)
                edge = std::min(edge, jumped_ ? time_ - jump_ : jump_ - time_);
            const int driven = chord_ ? signal : std::clamp(signal + signal / 2, -27500, 27500);
            wet_ = (driven * int(edge * 256 / Ramp)) >> 8;
            phase_ += step_ * WetDivider;
            if (phase_ >= span_)
                phase_ -= span_;
        }
        time_ += speed_ * WetDivider;
        blend_ = std::min({age - wetStartAge_, remaining, BlendFrames}) * (chord_ ? 112 : 202) / BlendFrames;
    }

    inline static int16_t history_[Size]{};
    inline static Marker markers_[Size / MarkerFrames]{};
    Slice slices_[MaxKana]{};
    unsigned written_ = 0, audibleEnd_ = 0, sliceCount_ = 0;
    unsigned replayHead_ = 0, replaySlice_ = 0, replayStart_ = 0, replayCursor_ = 0, replayGap_ = 0;
    unsigned first_ = 0, span_ = 0, phase_ = 0, step_ = 0, rate_ = 256, wetStartAge_ = 0;
    int sample_ = 0, audibleFloor_ = 800, wet_ = 0;
    uint32_t random_ = 0xa31fc25bu;
    unsigned time_ = 0, carrier_ = 0, onMs_ = 0, gapMs_ = 0, jump_ = 0, carrierStep_ = 0;
    unsigned speed_ = 256, pitch_ = 256, hold_ = 2, drop_ = 7, holdLeft_ = 0, quietShift_ = 0;
    unsigned samplesToWet_ = 0, blend_ = 0;
    bool chord_ = false, replay_ = false, grainActive_ = false, emitLabel_ = false, jumped_ = false;
};

LpcVoice voice;
RecordedGlitch glitch;
Controls controls;
Command queue[QueueSize];
uint8_t read = 0, queued = 0;
uint8_t nextLabel = NoLabel;
bool active = false;
bool cut = false;
bool glitchCanceled = false;
Mode mode = Mode::Speech;
Mouth vowel = Mouth::Closed;
Phrase phrase;
uint8_t phraseNext = 0;
uint8_t phraseVoiceCount = 1, phraseVoiceIndex = 0;
uint8_t voiceKana = 0;
unsigned pauseRemaining = 0;
uint8_t velocity = 127;
float wordGain = 0, amplitude = 0;
float lastAudio = 0;
float fadeFrom = 0;
unsigned fade = 0;
constexpr unsigned FadeSamples = SampleRate / 1000;

Mouth vowelFor(const char *name) {
    switch (name[std::strlen(name) - 1]) {
    case 'A': return Mouth::A;
    case 'I': return Mouth::I;
    case 'U': return Mouth::U;
    case 'E': return Mouth::E;
    case 'O': return Mouth::O;
    case 'N': return Mouth::N;
    default: return Mouth::Closed;
    }
}

struct PhraseRange {
    uint16_t first;
    uint16_t end;
    uint16_t hold;
};

const PhraseRange &phraseRange(uint8_t kana) {
    static PhraseRange ranges[KanaCount]{};
    auto &range = ranges[kana];
    if (range.end)
        return range;

    const auto &word = words[kana];
    float peak = 0, voicedPeak = 0;
    for (unsigned i = 0; i < word.count; ++i) {
        const auto &frame = word.frames[i];
        peak = std::max(peak, frame.rms);
        if (frame.pitch)
            voicedPeak = std::max(voicedPeak, frame.rms);
    }

    // Keep quieter consonant attacks. The lead-in and tail here are the
    // low-energy padding of isolated kana, not the explicit punctuation pause.
    constexpr unsigned FrameTicks = 120, AttackGuard = 84;
    const float lead = peak * .018f, tail = peak * .08f;
    unsigned first = 0, last = word.count - 1;
    while (first < last && word.frames[first].rms < lead)
        ++first;
    while (last > first && word.frames[last].rms < tail)
        --last;

    const unsigned start = first * FrameTicks;
    const unsigned end = (last + 1) * FrameTicks;
    unsigned hold = 0;
    for (unsigned i = last + 1; i > first; --i) {
        const auto &frame = word.frames[i - 1];
        const unsigned center = (i - 1) * FrameTicks + FrameTicks / 2;
        if (center < end && center + FrameTicks < word.samples && frame.pitch &&
            frame.rms > voicedPeak * .50f) {
            hold = center;
            break;
        }
    }
    range = {uint16_t(start > AttackGuard ? start - AttackGuard : 0),
             uint16_t(end < word.samples ? end : word.samples), uint16_t(hold)};
    return range;
}

void setVoiceEffect() {
    if (controls.effect == Effect::Accent && controls.amount) {
        const float amount = controls.amount * (1.0f / 63);
        const float scale = std::sqrt(amount) / 12.0f;
        const bool rising = (phraseVoiceIndex & 1u) == 0;
        const bool final = phraseVoiceIndex + 1 == phraseVoiceCount;
        const float start = rising ? -10.0f : 10.0f;
        const float middle = rising ? 9.0f : -10.0f;
        const float end = rising ? 10.0f : -10.0f;
        const float finish = final ? end + (.5f + .5f * amount) * (17.0f - end) : end;
        voice.pitchContour(std::exp2(start * scale), std::exp2(middle * scale),
                           std::exp2(finish * scale));
    } else {
        voice.pitchContour(1, 1, 1);
    }
    if (controls.effect == Effect::Stretch && controls.amount && vowel != Mouth::N) {
        const auto hold = phraseRange(voiceKana).hold;
        voice.vowelHold(hold, hold ? 300u * controls.amount : 0); // 25 ms per step at 12 kHz
    } else {
        voice.vowelHold(0, 0);
    }
}

void setVoiceControls() {
    voice.controls(controls.speed, controls.pitch / 256.0f,
                   controls.effect == Effect::Rise ? controls.amount : 0);
}

void startKana(uint8_t kana, uint8_t label, bool replaced = false,
               bool joined = false, bool joinNext = false) {
    nextLabel = label;
    active = true;
    fade = replaced || (controls.stutter && glitch.engaged()) ? FadeSamples : 0;
    fadeFrom = lastAudio;
    glitch.beginKana(kana == PauseKana ? NoLabel : kana);
    if (kana == PauseKana) {
        pauseRemaining = SampleRate * 65 / 1000;
        return;
    }
    pauseRemaining = 0;
    voiceKana = kana;
    vowel = vowelFor(names[kana]);
    const float nextGain = gains[kana];
    if (joined)
        voice.join(kana, phraseRange(kana).first, wordGain / nextGain);
    else
        voice.start(kana, controls.effect == Effect::Rise ? controls.amount : 0);
    if (joinNext)
        voice.joinAfter(phraseRange(kana).end);
    wordGain = nextGain;
    amplitude = OutputGain * velocity / (127.0f * 32768.0f);
    setVoiceControls();
    setVoiceEffect();
}

void startPhraseKana(bool replaced = false) {
    const unsigned position = phraseNext++;
    const auto kana = phrase.kana[position];
    if (position && phrase.kana[position - 1] != PauseKana)
        ++phraseVoiceIndex;
    const bool joined = position != 0 && phrase.kana[position - 1] != PauseKana;
    const bool joinNext = phraseNext < phrase.length && phrase.kana[phraseNext] != PauseKana;
    startKana(kana, kana == PauseKana ? NoLabel : kana, replaced, joined, joinNext);
}

void start(const Command &command, bool replaced = false) {
    glitch.clear(command.velocity);
    glitchCanceled = false;
    mode = command.mode;
    velocity = command.velocity;
    cut = false;
    phrase = command.phrase;
    phraseNext = 0;
    phraseVoiceIndex = 0;
    if (phrase.length) {
        phraseVoiceCount = 0;
        for (uint8_t i = 0; i < phrase.length; ++i) {
            const auto kana = phrase.kana[i];
            if (kana == PauseKana)
                continue;
            ++phraseVoiceCount;
        }
        startPhraseKana(replaced);
    } else {
        phraseVoiceCount = 1;
        const auto label = command.label == NoLabel ? command.kana : command.label;
        startKana(command.kana, command.continuation ? NoLabel : label, replaced);
    }
}

void finishKana() {
    active = false;
    if (phraseNext == phrase.length && (!queued || !queue[read].continuation))
        nextLabel = StopLabel;
}

void release() {
    phraseNext = phrase.length;
    pauseRemaining = 0;
    active = false;
    cut = false;
    glitch.stop();
    glitchCanceled = controls.stutter;
    nextLabel = StopLabel;
    fade = FadeSamples;
    fadeFrom = lastAudio;
}

}  // namespace

void configure(const Controls &next) {
    const bool effectChanged = next.effect != controls.effect || next.amount != controls.amount;
    controls = next;
    setVoiceControls();
    glitch.controls(controls);
    if (!controls.stutter) {
        glitchCanceled = false;
        if (glitch.engaged()) {
            if (glitch.active())
                nextLabel = StopLabel;
            glitch.stop();
            fade = FadeSamples;
            fadeFrom = lastAudio;
        }
    }
    if (effectChanged) {
        const float amount = controls.amount * (1.0f / 63);
        voice.excitationEffects(controls.effect == Effect::Growl ? amount : 0,
                                controls.effect == Effect::Chord ? amount : 0,
                                controls.effect == Effect::Bend ? controls.amount : 0,
                                controls.effect >= Effect::Dalek && controls.amount);
        if (active && !pauseRemaining)
            setVoiceEffect();
    }
}

void apply(const Command &command) {
    switch (command.type) {
    case CommandType::PanelTrigger:
    case CommandType::Play:
        if ((!command.phrase.length && command.kana >= KanaCount) || !command.velocity)
            return;
        if (command.type == CommandType::PanelTrigger && command.mode == Mode::Speech &&
            (active || queued || phraseNext < phrase.length || nextLabel != NoLabel)) {
            // Speech keeps one pending panel trigger. A new pulse replaces it
            // without cutting the current phrase or displacing a USB command.
            if (!queued) {
                queue[read] = command;
                queued = 1;
            } else if (queue[read].type == CommandType::PanelTrigger &&
                       queue[read].mode == Mode::Speech) {
                queue[read] = command;
            }
            return;
        }
        if (command.mode == Mode::Queue) {
            if (queued < QueueSize) {
                queue[(read + queued) % QueueSize] = command;
                ++queued;
            }
        } else {
            queued = 0;
            if ((active || glitch.active()) && nextLabel == NoLabel) {
                // Report the cut, then start the replacement on the next sample.
                queue[read] = command;
                queued = 1;
                cut = true;
            } else {
                start(command, fade != 0);
            }
        }
        break;
    case CommandType::GateOff:
        if ((active || glitch.active()) && mode == Mode::Gate)
            cut = true;
        if (queued != 0 && queue[read].mode == Mode::Gate)
            queued = 0;
        break;
    case CommandType::ClearQueue:
        queued = 0;
        if ((active || glitch.active()) && mode == Mode::Gate)
            cut = true;
        break;
    case CommandType::StopAll:
        queued = 0;
        if (active || glitch.active()) {
            cut = true;
        } else if (controls.stutter) {
            glitchCanceled = true;
        }
        break;
    }
}

Sample render() {
    if (cut)
        release();
    if (!active && !glitch.active() && nextLabel == NoLabel && phraseNext < phrase.length)
        startPhraseKana();
    if (!active && !glitch.active() && nextLabel == NoLabel && queued) {
        const auto command = queue[read];
        read = (read + 1) % QueueSize;
        --queued;
        start(command, fade != 0);
    }
    const bool wet = controls.stutter && !glitchCanceled;
    if (wet && !active && !glitch.active() && nextLabel != StopLabel && glitch.startReplay()) {
        fade = FadeSamples;
        fadeFrom = lastAudio;
    }
    auto label = nextLabel;
    nextLabel = NoLabel;
    float audio = 0;
    Mouth mouth = Mouth::Closed;
    if (glitch.active()) {
        const auto sample = glitch.renderReplay();
        audio = sample.audio;
        mouth = sample.mouth;
        if (sample.label != NoLabel)
            label = sample.label;
    } else if (active && pauseRemaining) {
        glitch.record(0, Mouth::Closed);
        if (!--pauseRemaining)
            finishKana();
    } else if (active) {
        audio = voice.render() * wordGain * amplitude * 32768.0f;
        if (voice.mouth_open())
            mouth = vowel;
        const float magnitude = audio < 0 ? -audio : audio;
        if (magnitude > .8f) {
            const float excess = magnitude - .8f;
            const float limited = .8f + excess / (1.0f + excess / .19f);
            audio = audio < 0 ? -limited : limited;
        }
        const int pcm = glitch.record(audio, mouth);
        if (wet)
            audio = glitch.live(audio, pcm);
        if (voice.finished())
            finishKana();
    }
    if (fade) {
        const float remaining = float(fade--) / FadeSamples;
        audio += remaining * (fadeFrom - audio);
    }
    lastAudio = audio;
    return {audio, label, mouth};
}

bool playing() { return active || glitch.active() || queued || fade || phraseNext < phrase.length; }

const char *labelName(uint8_t label) {
    if (label < KanaCount)
        return names[label];
    switch (label) {
    case StartupLabels: return "ICHI";
    case StartupLabels + 1: return "TEN";
    case StartupLabels + 2: return "ZERO";
    case StopLabel: return "STOP";
    default: return "";
    }
}

const char *mouthCode(Mouth mouth) {
    constexpr const char *codes[] = {"-", "AA", "IY", "UW", "EH", "OH", "N"};
    return codes[unsigned(mouth)];
}

}  // namespace Kanabot
