// SPDX-License-Identifier: MIT
#include "panel.h"
#include "player.h"
#include "output_fx.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "kanabot/bank.h"

using namespace Kanabot;

static unsigned renderKana(uint8_t kana, uint16_t speed, uint8_t rise = 0, bool write = false,
                           uint16_t pitch = 256) {
    configure({speed, pitch, rise, false});
    apply({CommandType::Play, kana});
    unsigned frames = 0;
    bool heard = false;
    for (; frames < 48000; ++frames) {
        const auto sample = render();
        assert(std::isfinite(sample.audio) && std::abs(sample.audio) < 1);
        if (sample.label == StopLabel)
            break;
        assert(sample.label == (frames == 0 ? kana : NoLabel));
        heard |= std::abs(sample.audio) > .003f;
        if (write && std::fwrite(&sample.audio, sizeof(sample.audio), 1, stdout) != 1)
            std::abort();
    }
    const unsigned nativeFrames = (words[kana].samples * 256u + speed - 1) / speed;
    assert(heard && frames == (SampleRate / 12000) * (nativeFrames + 1));
    return frames;
}

static std::vector<uint8_t> labelsFor(unsigned frames) {
    std::vector<uint8_t> labels;
    for (unsigned i = 0; i < frames; ++i) {
        const auto sample = render();
        if (sample.label != NoLabel)
            labels.push_back(sample.label);
    }
    return labels;
}

static void testPanel() {
    const char *rows[][6] = {
        {"A", "I", "U", "E", "O"},
        {"KA", "KI", "KU", "KE", "KO"},
        {"SA", "SHI", "SU", "SE", "SO"},
        {"TA", "CHI", "TSU", "TE", "TO"},
        {"NA", "NI", "NU", "NE", "NO"},
        {"HA", "HI", "FU", "HE", "HO"},
        {"MA", "MI", "MU", "ME", "MO"},
        {"RA", "RI", "RU", "RE", "RO"},
        {"YA", "YU", "YO", "WA", "WO", "NN"},
    };
    for (unsigned bank = 0; bank < FactoryBanks; ++bank) {
        const unsigned positions = bank == 8 ? 6 : 5;
        for (unsigned pot = 0; pot <= 4095; ++pot)
            assert(std::strcmp(labelName(selectKana(bank, pot)), rows[bank][pot * positions / 4096]) == 0);
    }
    for (unsigned pot = 0; pot <= 4095; ++pot)
        assert(selectUserSlot(pot) == pot * 10 / 4096);
    assert(potScale(0, 2, 1) == 64 && potScale(2048, 2, 1) == 256 && potScale(4095, 2, 1) == 512);
    assert(potScale(0, 1, 2) == 128 && potScale(2048, 1, 2) == 256 && potScale(4095, 1, 2) == 1024);
    for (int pot = 1; pot <= 4095; ++pot) {
        assert(potScale(pot - 1, 2, 1) <= potScale(pot, 2, 1));
        assert(potScale(pot - 1, 1, 2) <= potScale(pot, 1, 2));
    }
    UserDisplay display;
    assert(display.prefix(10, 1, 0));
    assert(!display.prefix(110, 1, 0));
    assert(display.prefix(1010, 1, 0));
    assert(!display.prefix(1020, 2, 1));
    assert(display.prefix(2020, 2, 1));
    assert(!display.prefix(2320, 2, 1));
    display.hide();
    assert(display.prefix(2400, 2, 1));

    Encoder encoder{3};
    uint8_t bank = 0;
    for (unsigned i = 0; i < BankCount + 4; ++i)
        for (auto next : {1, 0, 2, 3})
            bank = stepBank(bank, encoder.edge(next));
    assert(bank == BankCount - 1);
    for (auto next : {2, 0, 1, 3})
        bank = stepBank(bank, encoder.edge(next));
    assert(bank == BankCount - 2);

    for (unsigned i = 0; i < BankCount + 4; ++i)
        for (auto next : {2, 0, 1, 3})
            bank = stepBank(bank, encoder.edge(next));
    assert(bank == 0);
    for (auto next : {1, 0, 2, 3})
        bank = stepBank(bank, encoder.edge(next));
    assert(bank == 1);
    assert(stepEffect(Effect::Rise, -1) == Effect::Rise);
    assert(stepEffect(Effect::Rise, 1) == Effect::Accent);
    assert(stepEffect(Effect::Accent, 1) == Effect::Stretch);
    assert(stepEffect(Effect::Stretch, 1) == Effect::Dalek);
    assert(stepEffect(Effect::Bend, 1) == Effect::Bend);
    assert(stepEffect(Effect::Stretch, -1) == Effect::Accent);
    for (unsigned index = 0; index < unsigned(Effect::Count); ++index) {
        const auto fx = Effect(index);
        assert(effectAmount(96, fx) == 0);
        assert(effectAmount(4095, fx) == (wideEffectAmount(fx) ? 63 : 12));
    }
}

static void testRomaji() {
    Phrase phrase;
    assert(parseRomaji("konnichiwa", phrase).error == ParseError::None);
    assert((std::vector<uint8_t>(phrase.kana, phrase.kana + phrase.length) ==
            std::vector<uint8_t>{9, 45, 21, 16, 43}));
    assert(parseRomaji("ka, shi tsu", phrase).error == ParseError::None);
    assert((std::vector<uint8_t>(phrase.kana, phrase.kana + phrase.length) ==
            std::vector<uint8_t>{5, PauseKana, 11, 17}));
    assert(parseRomaji("n'ya tyu gakkou", phrase).error == ParseError::None);
    assert(phrase.kana[0] == 45 && phrase.kana[1] == 35 && std::strcmp(labelName(phrase.kana[2]), "CHU") == 0 &&
           phrase.kana[4] == PauseKana);
    assert(parseRomaji("ka x", phrase).position == 3);
    const char tooLong[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    assert(parseRomaji(tooLong, phrase).error == ParseError::TooManyKana);
    for (uint8_t kana = 0; kana < KanaCount; ++kana) {
        assert(parseRomaji(labelName(kana), phrase).error == ParseError::None);
        assert(phrase.length == 1 && phrase.kana[0] == kana);
    }
    configure({});
    Command played{CommandType::Play};
    assert(parseRomaji("ka, shi tsu", played.phrase).error == ParseError::None);
    apply(played);
    assert((labelsFor(SampleRate * 3) == std::vector<uint8_t>{5, 11, 17, StopLabel}));
    played.mode = Mode::Gate;
    apply(played);
    assert(render().label == 5);
    apply({CommandType::GateOff});
    assert((labelsFor(SampleRate) == std::vector<uint8_t>{StopLabel}));
    played.mode = Mode::Queue;
    apply(played);
    apply(played);
    assert((labelsFor(SampleRate * 4) == std::vector<uint8_t>{5, 11, 17, StopLabel,
                                                            5, 11, 17, StopLabel}));
}

static void testPanelModes() {
    configure({});
    Command phrase{CommandType::PanelTrigger};
    assert(parseRomaji("arigato", phrase.phrase).error == ParseError::None);
    Command incoming{CommandType::PanelTrigger, 7};
    apply(phrase);
    assert(render().label == 0);
    apply(incoming);
    apply({CommandType::GateOff});
    incoming.kana = 9;
    apply(incoming);
    assert((labelsFor(SampleRate * 3) == std::vector<uint8_t>{39, 46, 19, StopLabel, 9, StopLabel}));

    apply({CommandType::PanelTrigger, 5});
    while (playing())
        render();
    apply(incoming);
    assert((labelsFor(SampleRate) == std::vector<uint8_t>{StopLabel, 9, StopLabel}));

    phrase.mode = incoming.mode = Mode::Gate;
    apply(phrase);
    assert(render().label == 0);
    apply(incoming);
    assert(render().label == StopLabel);
    assert(render().label == 9);
    apply({CommandType::GateOff});
    assert((labelsFor(SampleRate) == std::vector<uint8_t>{StopLabel}));

    phrase.mode = incoming.mode = Mode::Queue;
    apply(phrase);
    assert(render().label == 0);
    incoming.kana = 7;
    apply(incoming);
    incoming.kana = 9;
    apply(incoming);
    assert((labelsFor(SampleRate * 3) ==
            std::vector<uint8_t>{39, 46, 19, StopLabel, 7, StopLabel, 9, StopLabel}));
}

static std::vector<float> phraseAudio(const char *text, const Controls &controls,
                                      std::vector<unsigned> *onsets = nullptr) {
    configure(controls);
    Command phrase{CommandType::Play};
    assert(parseRomaji(text, phrase.phrase).error == ParseError::None);
    apply(phrase);
    std::vector<float> audio;
    unsigned labels = 0;
    for (unsigned frames = 0; frames < SampleRate * 4; ++frames) {
        const auto sample = render();
        assert(std::isfinite(sample.audio) && std::abs(sample.audio) < 1);
        if (onsets && sample.label != NoLabel)
            onsets->push_back(frames);
        if (sample.label == StopLabel) {
            assert(labels == 4);
            return audio;
        }
        audio.push_back(sample.audio);
        if (sample.label != NoLabel) {
            constexpr const char *names[] = {"A", "RI", "GA", "TO"};
            assert(labels < 4 && std::strcmp(labelName(sample.label), names[labels++]) == 0);
        }
    }
    std::abort();
}

static void testStutter() {
    configure({});
    Command command{CommandType::Play};
    assert(parseRomaji("arigato", command.phrase).error == ParseError::None);
    const std::vector<uint8_t> expected{0, 39, 46, 19, StopLabel};
    std::vector<float> dry;
    apply(command);
    while (playing()) {
        const auto sample = render();
        dry.push_back(sample.audio);
    }
    const auto stop = render();
    assert(stop.label == StopLabel);
    dry.push_back(stop.audio);

    configure({256, 256, 0, true});
    apply(command);
    std::vector<uint8_t> labels;
    std::vector<float> wet;
    for (unsigned i = 0; i < dry.size(); ++i) {
        const auto sample = render();
        assert(std::isfinite(sample.audio) && std::abs(sample.audio) < 1);
        wet.push_back(sample.audio);
        if (sample.label != NoLabel)
            labels.push_back(sample.label);
    }
    assert(labels == expected);
    assert(std::equal(dry.begin(), dry.begin() + SampleRate * 4 / 100, wet.begin()));
    assert(wet != dry);

    const auto replay = labelsFor(SampleRate * 3);
    assert(replay.size() >= expected.size() * 2);
    for (size_t i = 0; i < replay.size(); ++i)
        assert(replay[i] == expected[i % expected.size()]);
    configure({});
    assert((labelsFor(SampleRate / 4) == std::vector<uint8_t>{StopLabel}));
    assert(!playing());

    // Replayed adjacent syllables still get separate onsets even when the kana is the same.
    assert(parseRomaji("nana", command.phrase).error == ParseError::None);
    apply(command);
    labelsFor(SampleRate * 2);
    configure({256, 256, 12, true, Effect::Rise});
    const auto adjacent = labelsFor(SampleRate);
    assert(adjacent.size() >= 3 && adjacent[0] == 20 && adjacent[1] == 20 && adjacent[2] == StopLabel);
    configure({});
    labelsFor(SampleRate / 4);
    assert(!playing());

    configure({1024, 64, 63, true, Effect::Accent});
    apply({CommandType::Play, 5, Mode::Gate});
    labelsFor(SampleRate / 4);
    assert(playing());
    apply({CommandType::GateOff});
    assert((labelsFor(SampleRate) == std::vector<uint8_t>{StopLabel}));
    assert(!playing());

    configure({256, 256, 12, true, Effect::Stretch});
    apply({CommandType::Play, 5, Mode::Queue});
    apply({CommandType::Play, 7, Mode::Queue});
    const auto held = labelsFor(SampleRate * 2);
    assert(held.size() >= 4 && held[0] == 5 && held[1] == StopLabel && held[2] == 7);
    configure({});
    labelsFor(SampleRate);
    assert(!playing());

    apply({CommandType::Play, 0, Mode::Speech, 1});
    labelsFor(SampleRate);
    configure({256, 256, 12, true, Effect::Rise});
    bool heard = false;
    for (unsigned i = 0; i < SampleRate / 4; ++i)
        heard |= std::abs(render().audio) > .0001f;
    assert(heard && playing());
    apply({CommandType::StopAll});
    assert((labelsFor(SampleRate / 4) == std::vector<uint8_t>{StopLabel}));
    assert(!playing());
    configure({});

    assert(parseRomaji("ka ki ku ke ko sa shi su se so ta chi tsu te to na ni nu ne no",
                       command.phrase).error == ParseError::None);
    apply(command);
    const auto longPhrase = labelsFor(SampleRate * 12);
    assert(longPhrase.size() == 21 && longPhrase.back() == StopLabel && !playing());
    configure({256, 256, 12, true, Effect::Rise});
    const auto wrapped = labelsFor(SampleRate * 4);
    const auto end = std::find(wrapped.begin(), wrapped.end(), StopLabel);
    assert(end != wrapped.end());
    const auto count = end - wrapped.begin();
    assert(count > 2 && count < 20);
    assert(std::equal(wrapped.begin(), end, longPhrase.end() - count - 1));
    configure({});
    labelsFor(SampleRate / 4);
}

static void testChordError() {
    const auto chord = phraseAudio("arigato", {216, 154, 56, false, Effect::Chord});
    const auto stutter = phraseAudio("arigato", {216, 154, 56, true, Effect::Chord});
    assert(chord.size() == stutter.size() && chord != stutter);
    assert(std::equal(chord.begin(), chord.begin() + SampleRate * 4 / 100, stutter.begin()));
    const auto replay = labelsFor(SampleRate * 2);
    const std::vector<uint8_t> expected{0, 39, 46, 19, StopLabel};
    assert(replay.size() >= expected.size());
    assert(std::equal(expected.begin(), expected.end(), replay.begin()));
    configure({});
    labelsFor(SampleRate / 4);

    // Low MIDI velocities can have more gain compensation than the chord's bit reduction.
    configure({256, 256, 63, true, Effect::Chord});
    apply({CommandType::Play, 0, Mode::Speech, 1});
    for (unsigned i = 0; i < SampleRate / 2; ++i) {
        const auto sample = render();
        assert(std::isfinite(sample.audio) && std::abs(sample.audio) < 1);
    }
    configure({});
    labelsFor(SampleRate / 4);
}

static void testEffects(const std::vector<float> &dry) {
    for (auto fx : {Effect::Growl, Effect::Chord, Effect::Bend}) {
        assert(phraseAudio("arigato", {256, 256, 0, false, fx}) == dry);
        const auto wet = phraseAudio("arigato", {256, 256, 63, false, fx});
        assert(wet.size() == dry.size() && wet != dry);
        configure({1024, 512, 63, false, fx});
        for (uint8_t kana = 0; kana < KanaCount; ++kana) {
            apply({CommandType::Play, kana});
            unsigned frames = 0;
            while (playing()) {
                const auto sample = render();
                assert(std::isfinite(sample.audio) && std::abs(sample.audio) < 1);
                assert(++frames < SampleRate);
            }
            assert(render().label == StopLabel);
        }
    }

    OutputEffects fx;
    for (auto type : {Effect::Dalek, Effect::Reverb, Effect::Tremolo}) {
        fx.configure(type, 0);
        assert(!fx.active());
        fx.configure(type, 63);
        assert(fx.active());
        bool changed = false;
        for (const float sample : dry) {
            const int pcm = sample * 32767;
            const int wet = fx.process(pcm);
            assert(wet >= -32768 && wet <= 32767);
            changed |= wet != pcm;
        }
        assert(changed);
    }

    fx.configure(Effect::Reverb, 63);
    fx.process(16000);
    bool tail = false;
    for (unsigned i = 0; i < SampleRate / 4; ++i)
        tail |= fx.process(0) != 0;
    assert(tail);
    fx.configure(Effect::Dalek, 0);
    fx.configure(Effect::Reverb, 63);
    for (unsigned i = 0; i < SampleRate / 2; ++i)
        assert(fx.process(0) == 0);
}

int main(int argc, char **argv) {
    if (argc == 2) {
        const auto rise = std::atoi(argv[1]);
        assert(rise >= 0 && rise <= 12);
        for (uint8_t kana = 0; kana < KanaCount; ++kana)
            renderKana(kana, 256, rise, true);
        return 0;
    }

    testPanel();
    testRomaji();
    testPanelModes();
    std::vector<unsigned> normalOnsets, fastOnsets;
    const auto normal = phraseAudio("arigato", {}, &normalOnsets);
    testEffects(normal);
    const auto fast = phraseAudio("arigato", {1024, 256, 0, false}, &fastOnsets);
    assert(normal.size() < SampleRate * 1.5 && fast.size() < SampleRate * .40);
    assert(phraseAudio("a, ri, ga, to", {1024, 256, 0, false}).size() >
           fast.size() + SampleRate * .15);
    assert(phraseAudio("arigato", {256, 256, 0, false, Effect::Accent}) == normal);
    assert(phraseAudio("arigato", {256, 256, 0, false, Effect::Stretch}) == normal);
    const auto accentMid = phraseAudio("arigato", {256, 256, 32, false, Effect::Accent});
    const auto accent = phraseAudio("arigato", {256, 256, 63, false, Effect::Accent});
    assert(accentMid.size() == normal.size() && accentMid != normal);
    assert(accent.size() == normal.size() && accent != normal && accent != accentMid);
    for (const uint16_t speed : {256, 1024}) {
        std::vector<unsigned> wetOnsets;
        const auto &dryOnsets = speed == 256 ? normalOnsets : fastOnsets;
        const auto stretch = phraseAudio("arigato", {speed, 256, 12, false, Effect::Stretch},
                                         &wetOnsets);
        assert(stretch.size() > dryOnsets.back());
        assert(wetOnsets.size() == dryOnsets.size());
        for (size_t i = 1; i < wetOnsets.size(); ++i) {
            const int wetLength = wetOnsets[i] - wetOnsets[i - 1];
            const int dryLength = dryOnsets[i] - dryOnsets[i - 1];
            const int hold = wetLength - dryLength;
            assert(std::abs(hold - int(SampleRate * 3 / 10)) < 8);
        }
    }
    for (uint8_t kana = 0; kana < KanaCount; ++kana) {
        assert(std::strcmp(labelName(kana), names[kana]) == 0);
        renderKana(kana, 256);
    }
    renderKana(37, 128, 12); // YO
    renderKana(17, 512, 12); // TSU
    renderKana(11, 1024, 12); // SHI
    renderKana(0, 256, 0, false, 64); // A at the PITCH minimum
    renderKana(5, 1024, 12, false, 64); // KA at minimum PITCH and maximum SPEED and Rise
    configure({});

    apply({CommandType::Play, 5, Mode::Queue});
    apply({CommandType::Play, 5, Mode::Queue});
    apply({CommandType::Play, 38, Mode::Queue});
    assert((labelsFor(96000) == std::vector<uint8_t>{5, StopLabel, 5, StopLabel, 38, StopLabel}));

    apply({CommandType::Play, 41, Mode::Queue, 127, StartupLabels});
    apply({CommandType::Play, 1, Mode::Queue, 127, NoLabel, true});
    assert((labelsFor(96000) == std::vector<uint8_t>{StartupLabels, StopLabel}));

    apply({CommandType::Play, 5, Mode::Gate});
    assert(render().label == 5);
    apply({CommandType::GateOff});
    assert(render().label == StopLabel);

    apply({CommandType::Play, 5});
    assert(render().label == 5);
    apply({CommandType::Play, 7});
    assert(render().label == StopLabel);
    assert(render().label == 7);
    labelsFor(48000);

    testStutter();
    testChordError();

    std::puts("104 kana, live controls, playback events and panel navigation passed");
}
