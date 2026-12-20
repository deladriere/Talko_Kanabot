// Upstream Kanabot renderer with Talko control hooks. See licenses/Kanabot-MIT.txt.
#pragma once
#include <cmath>
#include <cstdint>
#include "bank.h"

class LpcVoice {
 public:
    void start(unsigned index, int rise) {
        word_ = index;
        rise_ = rise;
        age_ = startAge_ = 0;
        holdElapsed_ = 0;
        end_ = words[index].samples;
        joinStep_ = JoinTicks + 1;
        joinedIn_ = joinedOut_ = false;
        level_ = 0;
        voiced_ = false;
#ifdef KANABOT_FIXED_POINT
        normalizationTicks_ = 0;
        riseFactor_ = 1;
#endif
        phase_ = deemphasis_ = previous_input_ = previous_highpass_ = 0;
        fifthPhase_ = PulsePhase / 5;
        octavePhase_ = PulsePhase / 3;
        chordStep_ = 0;
        fifthPulse_ = octavePulse_ = 0;
        growlNoiseTicks_ = 0;
        growlAlternate_ = false;
        previous_ = current_ = 0;
        subframe_ = 0;
        random_ = 1984;
        for (auto &value : state_) value = 0;
        active_ = true;
    }
    void join(unsigned index, unsigned from, float gainRatio) {
        joinFrom_ = frameAt(words[word_], lastAge_, rise_);
        joinFrom_.rms *= gainRatio;
        joinTo_ = frameAt(words[index], from, rise_);
        joinStep_ = 0;
        word_ = index;
        age_ = from << 8;
        startAge_ = from;
        holdElapsed_ = 0;
        end_ = words[index].samples;
        joinedIn_ = true;
        joinedOut_ = false;
        active_ = true;
    }

    void joinAfter(unsigned end) {
        end_ = end;
        joinedOut_ = true;
    }

    void controls(unsigned speed, float pitch, int rise) {
        step_ = speed;
        pitch_scale_ = pitch;
        rise_ = rise;
    }
    void vowelHold(unsigned frame, unsigned ticks) {
        holdAt_ = frame << 8;
        holdDuration_ = ticks;
    }

    void excitationEffects(float growl, float chord, unsigned bend, bool newEffect) {
        growlDepth_ = growl;
        growlNoise_ = std::fmax(0.0f, growl - .33f) * 1.15f;
        chordRoot_ = 1.0f - .25f * chord;
        chordFifth_ = .56f * chord;
        chordOctave_ = .65f * std::fmax(0.0f, chord - .28f);
        bend_ = bend * 3;
#ifdef KANABOT_FIXED_POINT
        normalizationMask_ = newEffect ? 7 : 3;
        normalizationTicks_ = 0;
#else
        (void)newEffect;
#endif
    }

    void pitchContour(float start, float middle, float end) {
        contour_ = start != 1.0f || middle != 1.0f || end != 1.0f;
        if (contour_) {
            contourStart_ = start;
            contourMiddle_ = middle;
            firstSlope_ = middle - start;
            secondSlope_ = end - middle;
            contourRate_ = 2.0f / (end_ - startAge_);
        }
    }

    bool has_sound() const { return level_ > .003f; }
    bool finished() const { return !active_ && subframe_ == 0; }
    bool mouth_open() const { return active_ && voiced_ && has_sound(); }
    float render() {
        if (subframe_ == 0) {
            previous_ = current_;
            current_ = tick();
        }
#ifdef KANABOT_HALF_RATE
        const float result = subframe_ == 0 ? previous_ : (previous_ + current_) * .5f;
        subframe_ ^= 1;
#else
        const float result = previous_ + (current_ - previous_) * (subframe_ / 4.0f);
        subframe_ = (subframe_ + 1) % 4;
#endif
        return result;
    }
 private:
    static constexpr unsigned FrameTicks = 120;
    static constexpr uint32_t PulsePhase = 1u << 24;
    static constexpr unsigned JoinTicks = 40;

    static float riseFactor(unsigned age, unsigned length, int rise) {
        float progress = (age / float(length) - .30f) / .45f;
        progress = std::fmin(1.0f, std::fmax(0.0f, progress));
        progress = progress * progress * (3 - 2 * progress);
        return std::exp2(rise * progress / 12.0f);
    }

    static LpcFrame frameAt(const LpcWord &word, unsigned age, int rise) {
        const unsigned index = age / FrameTicks;
        const auto &a = word.frames[index];
        const auto &b = word.frames[index + 1 < word.count ? index + 1 : index];
        const int offset = age % FrameTicks;
        const float blend = offset / float(FrameTicks);
        LpcFrame result = a;
        for (unsigned j = 0; j < 16; ++j) {
            const int delta = int(b.k[j]) - a.k[j];
            result.k[j] = a.k[j] + delta * offset / int(FrameTicks);
        }
        result.rms = a.rms * (1 - blend) + b.rms * blend;
        if (a.pitch) {
            float pitch = a.pitch;
            if (b.pitch)
                pitch += (b.pitch - a.pitch) * blend;
            if (rise)
                pitch *= riseFactor(age, word.samples, rise);
            result.pitch = uint16_t(pitch);
        }
        return result;
    }

    float noise() {
        random_ ^= random_ << 13;
        random_ ^= random_ >> 17;
        random_ ^= random_ << 5;
        return (int32_t(random_ >> 8) - 8388608) * (1.7320508f / 8388608.0f);
    }

    float tick() {
        const auto &word = words[word_];
        if (!active_) return 0;
        // Playback position advances in Q8, independently of the excitation pitch.
        const unsigned age = age_ >> 8;
        if (age >= end_) {
            active_ = false;
            return joinedOut_ ? current_ : 0;
        }
        lastAge_ = age;
        const bool joining = joinStep_ < JoinTicks;
        const unsigned index = age / FrameTicks;
        const unsigned next = index + 1 < word.count ? index + 1 : index;
        const unsigned offset = joining ? joinStep_ * (FrameTicks / JoinTicks) : age % FrameTicks;
        const float blend = offset / float(FrameTicks);
        const auto &a = joining ? joinFrom_ : word.frames[index];
        const auto &b = joining ? joinTo_ : word.frames[next];
#ifdef KANABOT_FIXED_POINT
        constexpr int32_t CoefficientUnit = 32768;
        int32_t coefficients[16];
        const int32_t blendQ15 = (offset * CoefficientUnit + FrameTicks / 2) / FrameTicks;
        for (unsigned j = 0; j < 16; ++j) {
            const int32_t from = a.k[j];
            const int32_t delta = int32_t(b.k[j]) - from;
            coefficients[j] = from + ((delta * blendQ15 + 16384) >> 15);
        }
        if (bend_) {
            coefficients[4] += ((25000 - coefficients[4]) * int32_t(bend_)) >> 8;
            coefficients[9] += ((-23000 - coefficients[9]) * int32_t(bend_)) >> 8;
        }
        // The lattice still interpolates all 16 coefficients at 12 kHz.
        // The slower gain estimate runs at 3 kHz, or 1.5 kHz with the added FX.
        const bool updateNormalization = normalizationTicks_ == 0;
        if (updateNormalization) {
            float product = 1;
            for (const int32_t coefficient : coefficients) {
                const auto power = CoefficientUnit * CoefficientUnit - coefficient * coefficient;
                product *= power * (1.0f / (CoefficientUnit * CoefficientUnit));
            }
            normalization_ = std::sqrt(std::fmax(product, 1e-15f));
        }
        normalizationTicks_ = (normalizationTicks_ + 1) & normalizationMask_;
#else
        constexpr bool updateNormalization = true;
        float coefficients[16], product = 1;
        for (unsigned j = 0; j < 16; ++j)
            coefficients[j] = (a.k[j] * (1 - blend) + b.k[j] * blend) / 32767.0f;
        if (bend_) {
            const float amount = bend_ / 256.0f;
            coefficients[4] += (25000 / 32768.0f - coefficients[4]) * amount;
            coefficients[9] += (-23000 / 32768.0f - coefficients[9]) * amount;
        }
        for (unsigned j = 0; j < 16; ++j)
            product *= 1 - coefficients[j] * coefficients[j];
#endif
        const float rms = a.rms * (1 - blend) + b.rms * blend;
        float excitation;
#ifdef KANABOT_FIXED_POINT
        constexpr int32_t SignalUnit = 1 << 20;
        int32_t growlDrive = 0;
#endif
        voiced_ = (joining && joinStep_ >= JoinTicks / 2 ? b.pitch : a.pitch) > 0;
        level_ = rms;
        if (voiced_) {
            float pitch = a.pitch / 16.0f;
            if (a.pitch && b.pitch)
                pitch += (b.pitch - a.pitch) / 16.0f * blend;
            else if (!a.pitch)
                pitch = b.pitch / 16.0f;
            if (!joining && rise_ != 0) {
#ifdef KANABOT_FIXED_POINT
                if (updateNormalization || prevRise_ != rise_ || joinStep_ == JoinTicks)
                    riseFactor_ = riseFactor(age, word.samples, rise_);
                prevRise_ = rise_;
                pitch *= riseFactor_;
#else
                pitch *= riseFactor(age, word.samples, rise_);
#endif
            }
            pitch *= pitch_scale_;
            if (contour_) {
                const float position = (age - startAge_) * contourRate_;
                pitch *= position < 1.0f ? contourStart_ + position * firstSlope_ :
                    contourMiddle_ + (position - 1.0f) * secondSlope_;
            }
            const float increment = pitch / 12000.0f;
            phase_ += increment;
            excitation = 0;
            if (phase_ >= 1) {
                phase_ -= std::floor(phase_);
                excitation = std::sqrt(12000.0f / pitch);
                if (growlDepth_) {
                    growlAlternate_ = !growlAlternate_;
                    excitation *= 1.0f + (growlAlternate_ ? .22f : -.88f) * growlDepth_;
                }
                if (chordFifth_) {
                    fifthPulse_ = excitation * chordFifth_;
                    octavePulse_ = excitation * chordOctave_;
                    excitation *= chordRoot_;
                }
            }
            if (growlNoise_) {
                if (!growlNoiseTicks_) {
#ifdef KANABOT_FIXED_POINT
                    growlNoisePcm_ = noise() * growlNoise_ * rms * normalization_ * SignalUnit;
#else
                    growlNoiseSample_ = growlNoise_ * noise();
#endif
                    growlNoiseTicks_ = 3;
                }
                --growlNoiseTicks_;
#ifdef KANABOT_FIXED_POINT
                growlDrive = growlNoisePcm_;
#else
                excitation += growlNoiseSample_;
#endif
            }
            if (chordFifth_) {
                // Mix the root, perfect fifth and octave before the single lattice.
                if (updateNormalization || !chordStep_)
                    chordStep_ = increment * PulsePhase;
                fifthPhase_ += chordStep_ + chordStep_ / 2;
                octavePhase_ += chordStep_ * 2;
                if (fifthPhase_ >= PulsePhase) {
                    fifthPhase_ -= PulsePhase;
                    excitation += fifthPulse_;
                }
                if (octavePhase_ >= PulsePhase) {
                    octavePhase_ -= PulsePhase;
                    excitation += octavePulse_;
                }
            }
            // TE and TO encode their soft release as a pitched frame.
            if (!joining && index == 6 && (word_ == 18 || word_ == 19)) {
                const float edge = std::fmin(offset, FrameTicks - offset);
                const float releaseGain = word_ == 18 ? 2.6f : 1.9f;
                excitation += noise() * (releaseGain * std::fmin(1.0f, edge / 24.0f));
            }
        } else {
            excitation = noise();
            // Lift the quiet K and TA release noise before the vowel.
            if (!joining && age < 9 * FrameTicks && ((word_ >= 5 && word_ <= 9) || word_ == 15))
                excitation *= 2.25f;
        }
#ifdef KANABOT_FIXED_POINT
        // Q15 reflection coefficients and Q20 filter delay lines. The pulse,
        // normalization, frame timing and output filters remain floating point.
        int32_t signal = growlDrive;
        if (excitation)
            signal += int32_t(excitation * rms * normalization_ * SignalUnit);
        for (int j = 15; j >= 0; --j) {
            signal -= latticeMultiply(coefficients[j], state_[j]);
            if (j < 15)
                state_[j + 1] = state_[j] + latticeMultiply(coefficients[j], signal);
        }
        state_[0] = signal;
        const float sample = signal * (1.0f / SignalUnit);
#else
        float sample = excitation * rms * std::sqrt(std::fmax(product, 1e-15f));
        for (int j = 15; j >= 0; --j) {
            sample -= coefficients[j] * state_[j];
            if (j < 15) state_[j + 1] = state_[j] + coefficients[j] * sample;
        }
        state_[0] = sample;
#endif
        deemphasis_ = sample + .85f * deemphasis_;
        const float highpass = deemphasis_ - previous_input_ + .962f * previous_highpass_;
        previous_input_ = deemphasis_;
        previous_highpass_ = highpass;
        const float attack = joinedIn_ ? 1.0f : std::fmin(1.0f, age / 60.0f);
        const float release = joinedOut_ || joining ? 1.0f :
            std::fmin(1.0f, (end_ - 1 - age) / 180.0f);
        if (joining) {
            ++joinStep_;
        } else {
            const auto next = age_ + step_;
            if (holdElapsed_ < holdDuration_ && age_ == holdAt_) {
                ++holdElapsed_;
            } else if (holdElapsed_ < holdDuration_ && age_ < holdAt_ && next >= holdAt_) {
                age_ = holdAt_;
            } else {
                age_ = next;
            }
            joinStep_ = JoinTicks + 1;
        }
        return highpass * attack * release;
    }
#ifdef KANABOT_FIXED_POINT
    static int32_t latticeMultiply(int32_t coefficient, int32_t value) {
        const int32_t high = value >> 15;
        const int32_t low = value & 32767;
        return coefficient * high + ((coefficient * low) >> 15);
    }
    unsigned normalizationTicks_ = 0, normalizationMask_ = 3;
    float normalization_ = 0, riseFactor_ = 1;
    int prevRise_ = 0;
    int32_t growlNoisePcm_ = 0;
    int32_t state_[16] = {};
#else
    float growlNoiseSample_ = 0;
    float state_[16] = {};
#endif
    float phase_ = 0, deemphasis_ = 0, previous_input_ = 0, previous_highpass_ = 0;
    float previous_ = 0, current_ = 0;
    unsigned word_ = 0, age_ = 0, lastAge_ = 0, end_ = 0, subframe_ = 0;
    unsigned startAge_ = 0, holdAt_ = 0, holdDuration_ = 0, holdElapsed_ = 0;
    uint32_t fifthPhase_ = 0, octavePhase_ = 0, chordStep_ = 0;
    unsigned bend_ = 0, growlNoiseTicks_ = 0;
    float fifthPulse_ = 0, octavePulse_ = 0;
    float growlDepth_ = 0, growlNoise_ = 0;
    float chordRoot_ = 1.0f, chordFifth_ = 0, chordOctave_ = 0;
    bool growlAlternate_ = false;
    bool contour_ = false;
    float contourStart_ = 1, contourMiddle_ = 1, firstSlope_ = 0, secondSlope_ = 0;
    float contourRate_ = 0;
    LpcFrame joinFrom_{}, joinTo_{};
    unsigned joinStep_ = JoinTicks + 1;
    bool joinedIn_ = false, joinedOut_ = false;
    unsigned step_ = 256;
    float pitch_scale_ = 1, level_ = 0;
    int rise_ = 0;
    bool voiced_ = false;
    uint32_t random_ = 1984;
    bool active_ = false;
};
