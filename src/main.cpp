// SPDX-License-Identifier: MIT
#include "audio.h"
#include "panel.h"
#include "user_banks.h"
#include "version.h"

#include <Adafruit_TinyUSB.h>
#include <Arduino.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <hardware/clocks.h>
#include <hardware/gpio.h>
#include <hardware/pio.h>
#include <hardware/pwm.h>
#include <hardware/sync.h>

namespace {

using namespace Kanabot;

constexpr uint ErrorPin = 0, GatePin = 2, EncoderA = 3, EncoderB = 4;
constexpr uint SegmentA = 5, EncoderButton = 13, ModeB = 14, ModeA = 15, LedPin = 16;
constexpr uint Brightness = 100;
constexpr uint32_t IdleMs = 5 * 60 * 1000, GateDebounceUs = 1500;
constexpr uint8_t Digits[] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
constexpr uint8_t ModeGlyphs[] = {0x6d, 0x3d, 0x67}; // S, G, q
constexpr char ModeNames[] = "SGq";
constexpr uint8_t EffectGlyphs[] = {0x50, 0x77, 0x6d, 0x5e, 0x76, 0x7d, 0x39, 0x5c, 0x7c};
constexpr const char *EffectNames[] = {
    "rise", "accent", "stretch", "dalek", "reverb", "growl", "chord", "tremolo", "bend",
};
static_assert(sizeof(EffectGlyphs) == unsigned(Effect::Count));
static_assert(sizeof(EffectNames) / sizeof(*EffectNames) == unsigned(Effect::Count));
constexpr uint8_t Dot = 0x80;

Adafruit_USBD_MIDI midi;
uint8_t midiBank = 0;
Encoder encoder;
UserDisplay userDisplay;
volatile uint8_t bank = 0;
volatile bool fxPage = false;
volatile Effect effect = Effect::Rise;
volatile uint32_t clicks = 0, gatePulses = 0;
uint32_t lastGateEdge = 0, droppedCommands = 0;
Mode mode = Mode::Speech, pendingMode = Mode::Speech;
uint32_t modeChangedAt = 0, modeShownAt = 0, lastActivity = 0;
bool showMode = false;

struct Button {
    uint pin;
    bool raw = false, held = false;
    uint32_t changedAt = 0;

    bool update(uint32_t now) {
        const bool pressed = !gpio_get(pin);
        if (pressed != raw) {
            raw = pressed;
            changedAt = now;
        }
        if (held == raw || now - changedAt < 5)
            return false;
        held = raw;
        return true;
    }
};
Button selectButton{EncoderButton}, errorButton{ErrorPin};

struct Pot {
    uint pin;
    int filtered = 0, previous = 0;
    void begin() { previous = analogRead(pin); filtered = previous * 4; }
    int value() const { return filtered / 4; }
    bool update() {
        filtered += analogRead(pin) - value();
        if (std::abs(value() - previous) < 30)
            return false;
        previous = value();
        return true;
    }
};
Pot sound{26}, fx{27}, speed{28}, pitch{29};

uint8_t encoderState() {
    const uint32_t pins = gpio_get_all();
    return (((pins >> EncoderA) & 1u) << 1) | ((pins >> EncoderB) & 1u);
}

void encoderInterrupt() {
    const int movement = encoder.edge(encoderState());
    if (movement) {
        ++clicks;
        if (fxPage)
            effect = stepEffect(effect, movement);
        else
            bank = stepBank(bank, movement);
    }
}

void gateInterrupt() {
    const uint32_t now = micros();
    if (now - lastGateEdge >= GateDebounceUs) {
        lastGateEdge = now;
        ++gatePulses;
    }
}

Mode readMode() {
    const uint32_t pins = gpio_get_all();
    if (!(pins & (1u << ModeA)))
        return Mode::Speech;
    if (!(pins & (1u << ModeB)))
        return Mode::Queue;
    return Mode::Gate;
}

bool post(const Command &command) {
    if (send(command))
        return true;
    ++droppedCommands;
    return false;
}

void serviceMidi(uint32_t now) {
    for (unsigned i = 0; i < 16; ++i) {
        uint8_t packet[4];
        if (!midi.readPacket(packet))
            break;
        const uint8_t note = packet[2], value = packet[3];
        switch (packet[1] & 0xf0) {
        case 0x90:
            if (value && note >= 21 && note <= 108) {
                const unsigned kana = note - 21 + 88 * midiBank;
                if (kana < KanaCount) {
                    post({CommandType::Play, uint8_t(kana), Mode::Speech, value});
                    lastActivity = now;
                }
            }
            break;
        case 0xb0:
            if (note == 18)
                midiBank = value >= 64;
            else if (note == 120 || note == 123)
                post({CommandType::StopAll});
            break;
        }
    }
}

void serviceConsole(uint8_t selectedBank = 0, uint8_t selection = 0,
                    const Controls &controls = Controls{}) {
    constexpr char Request[] = "\x1eSAM\x1f";
    static unsigned requestOffset = 0;
    static char line[Editor::ReplyBytes], buffer[320];
    static size_t lineLength = 0;
    static bool overflow = false;
    static size_t sent = 0, length = 0;
    static int lastMouth = -1;
    static bool mouthEnabled = false, report = false;
    uint8_t label;
    if (!Serial) {
        sent = length = requestOffset = lineLength = 0;
        mouthEnabled = report = overflow = false;
        Editor::disconnect();
        for (unsigned i = 0; i < 64 && takeLabel(label); ++i) {}
        return;
    }
    for (unsigned i = 0; sent == length && i < 64 && Serial.available(); ++i) {
        const int byte = Serial.read();
        if (byte == Request[requestOffset]) {
            if (++requestOffset == sizeof(Request) - 1) {
                mouthEnabled = true;
                lastMouth = -1;
                requestOffset = 0;
            }
            continue;
        }
        requestOffset = byte == Request[0] ? 1 : 0;
        if (byte == '?' && !lineLength && !overflow) {
            report = true;
        } else if (byte == '\n') {
            line[lineLength] = 0;
            if (std::strncmp(line, Editor::Prefix, sizeof(Editor::Prefix) - 1) == 0) {
                char reply[Editor::ReplyBytes];
                if (overflow)
                    std::strcpy(reply, "ERR COMMAND");
                else
                    Editor::command(line + sizeof(Editor::Prefix) - 1, reply, !audioBusy(), post);
                length = std::snprintf(buffer, sizeof(buffer), "\x1eKANA %s\x1f", reply);
                sent = 0;
            }
            lineLength = 0;
            overflow = false;
        } else if (byte >= 32 && byte <= 126) {
            if (lineLength < sizeof(line) - 1)
                line[lineLength++] = char(byte);
            else
                overflow = true;
        }
    }
    const int available = Serial.availableForWrite();
    if (available <= 0)
        return;
    if (sent == length) {
        const auto mouth = outputMouth();
        int used;
        if (mouthEnabled && lastMouth != int(mouth)) {
            used = snprintf(buffer, sizeof(buffer), "\x1eSAM:%s\x1f", mouthCode(mouth));
            lastMouth = int(mouth);
        } else if (takeLabel(label)) {
            used = snprintf(buffer, sizeof(buffer), "%s\n", labelName(label));
        } else if (report) {
            const auto stats = audioStats();
            char bankName[4], slotName[8];
            const bool user = selectedBank >= FactoryBanks;
            snprintf(bankName, sizeof(bankName), user ? "U%u" : "%u",
                     user ? 1u + selectedBank - FactoryBanks : 1u + selectedBank);
            snprintf(slotName, sizeof(slotName), "%02u", 1u + selection);
            used = snprintf(buffer, sizeof(buffer),
                "Talko 2 Kanabot %u.%u bank=%s sound=%s midi_bank=%u\n"
                "AUDIO rate=%u budget_us=%u peak_us=%lu late_blocks=%lu underrun_samples=%lu "
                "dropped_labels=%lu dropped_commands=%lu clock_hz=%lu\n"
                "POTS speed_q8=%u pitch_q8=%u rise=%u fx=%s amount=%u stutter=%u mode=%c\n",
                unsigned(VersionMajor), unsigned(VersionMinor), bankName,
                user ? slotName : labelName(selection), 1u + midiBank, SampleRate, BlockBudgetUs,
                (unsigned long)stats.peakUs, (unsigned long)stats.lateBlocks,
                (unsigned long)stats.underruns, (unsigned long)stats.droppedLabels,
                (unsigned long)droppedCommands, (unsigned long)clock_get_hz(clk_sys),
                unsigned(controls.speed), unsigned(controls.pitch),
                controls.effect == Effect::Rise ? unsigned(controls.amount) : 0u,
                EffectNames[unsigned(controls.effect)], unsigned(controls.amount),
                unsigned(controls.stutter), ModeNames[unsigned(mode)]);
            report = false;
        } else {
            return;
        }
        sent = 0;
        length = used > 0 ? std::min(size_t(used), sizeof(buffer) - 1) : 0;
    }
    sent += Serial.write(reinterpret_cast<const uint8_t *>(buffer + sent),
                         std::min(length - sent, size_t(available)));
}

void draw(uint8_t glyph, unsigned brightness) {
    static unsigned previous = ~0u;
    const unsigned signature = glyph | (brightness << 8);
    if (signature == previous)
        return;
    previous = signature;
    for (uint i = 0; i < 8; ++i)
        pwm_set_gpio_level(SegmentA + i, (glyph & (1u << i)) ? brightness : 0);
}

unsigned errorBrightness(uint32_t now) {
    static uint32_t last = 0;
    static unsigned level = Brightness;
    if (now - last >= 50) {
        last = now;
        level = random(100) < 30 ? random(20, 70) : 80 + random(-10, 20);
        if (random(100) < 5)
            level = 0;
    }
    return level;
}

void showVersion() {
    Command intro{CommandType::Play, 0, Mode::Queue};
    if (parseRomaji("kanabotto baajon", intro.phrase).error == ParseError::None && post(intro)) {
        while (audioBusy()) { serviceConsole(); delay(1); }
        serviceConsole();
    }

    // WS2812 single-bit timings at 8 MHz. The output idles low between words.
    const uint16_t instructions[] = {
        uint16_t(pio_encode_out(pio_x, 1) | pio_encode_sideset(1, 0) | pio_encode_delay(2)),
        uint16_t(pio_encode_jmp_not_x(3) | pio_encode_sideset(1, 1) | pio_encode_delay(1)),
        uint16_t(pio_encode_jmp(0) | pio_encode_sideset(1, 1) | pio_encode_delay(4)),
        uint16_t(pio_encode_nop() | pio_encode_sideset(1, 0) | pio_encode_delay(4)),
    };
    const pio_program program{instructions, 4, -1};
    const uint sm = pio_claim_unused_sm(pio0, true);
    const uint offset = pio_add_program(pio0, &program);
    auto config = pio_get_default_sm_config();
    sm_config_set_wrap(&config, offset, offset + 3);
    sm_config_set_sideset(&config, 1, false, false);
    sm_config_set_sideset_pins(&config, LedPin);
    sm_config_set_out_shift(&config, false, true, 24);
    sm_config_set_clkdiv(&config, clock_get_hz(clk_sys) / 8000000.0f);
    pio_gpio_init(pio0, LedPin);
    pio_sm_set_consecutive_pindirs(pio0, sm, LedPin, 1, true);
    pio_sm_init(pio0, sm, offset, &config);
    pio_sm_set_enabled(pio0, sm, true);
    pio_sm_put_blocking(pio0, sm, 0);
    delay(5);

    auto part = [&](uint8_t glyph, uint32_t grb, uint8_t flashes,
                    uint8_t first, uint8_t second, uint8_t label, uint8_t trailingGlyph = 0) {
        draw(glyph, Brightness);
        post({CommandType::Play, first, Mode::Queue, 127, label});
        if (second != NoLabel)
            post({CommandType::Play, second, Mode::Queue, 127, NoLabel, true});
        for (uint8_t n = 0; n < flashes; ++n) {
            if (n == 1 && trailingGlyph)
                draw(trailingGlyph, Brightness);
            pio_sm_put_blocking(pio0, sm, grb << 8);
            for (unsigned i = 0; i < 150; ++i) { serviceConsole(); delay(1); }
            pio_sm_put_blocking(pio0, sm, 0);
            for (unsigned i = 0; i < 300; ++i) { serviceConsole(); delay(1); }
        }
        if (!flashes)
            delay(450);
        while (audioBusy()) { serviceConsole(); delay(1); }
        serviceConsole();
    };
    part(Digits[VersionMajor], 100u << 8, VersionMajor, 1, 16, StartupLabels); // I CHI
    part(Dot, 255, 1, 18, 45, StartupLabels + 1); // TE NN
    static_assert(VersionMajor < 10 && VersionMinor < 100);
    constexpr bool twoMinorDigits = VersionMinor >= 10;
    constexpr uint8_t minorFirstDigit = twoMinorDigits ? VersionMinor / 10 : VersionMinor;
    constexpr uint8_t minorLastGlyph = twoMinorDigits ? Digits[VersionMinor % 10] : 0;
    part(Digits[minorFirstDigit], 100u << 16, VersionMinor, 54, 42,
         StartupLabels + 2, minorLastGlyph); // ZE RO
    pio_sm_set_enabled(pio0, sm, false);
    pio_remove_program(pio0, &program, offset);
    pio_sm_unclaim(pio0, sm);
    pinMode(LedPin, OUTPUT);
    digitalWrite(LedPin, LOW);
}

}  // namespace

void setup() {
    pinMode(LedPin, OUTPUT);
    digitalWrite(LedPin, LOW);
    for (uint pin : {ErrorPin, GatePin, EncoderA, EncoderB, EncoderButton, ModeA, ModeB})
        pinMode(pin, INPUT_PULLUP);
    for (uint pin = SegmentA; pin < SegmentA + 8; ++pin) {
        const auto slice = pwm_gpio_to_slice_num(pin);
        pwm_set_wrap(slice, 255);
        pwm_set_gpio_level(pin, 0);
        gpio_set_function(pin, GPIO_FUNC_PWM);
        pwm_set_enabled(slice, true);
    }

    if (!TinyUSBDevice.isInitialized())
        TinyUSBDevice.begin(0);
    static char product[32];
    snprintf(product, sizeof(product), "Talko 2 Kanabot %u.%u", unsigned(VersionMajor), unsigned(VersionMinor));
    TinyUSBDevice.setProductDescriptor(product);
    TinyUSBDevice.setManufacturerDescriptor("Polaxis");
    midi.setStringDescriptor("Talko 2 Kanabot MIDI");
    midi.begin();
    Serial.begin(115200);

    analogReadResolution(12);
    for (auto *pot : {&sound, &fx, &speed, &pitch})
        pot->begin();

    Editor::begin();
    setupAudio();
    showVersion();
    encoder.last = encoderState();
    attachInterrupt(digitalPinToInterrupt(EncoderA), encoderInterrupt, CHANGE);
    attachInterrupt(digitalPinToInterrupt(EncoderB), encoderInterrupt, CHANGE);
    lastGateEdge = micros() - GateDebounceUs;
    attachInterrupt(digitalPinToInterrupt(GatePin), gateInterrupt, FALLING);
    mode = pendingMode = readMode();
    lastActivity = millis();
}

void loop() {
    const uint32_t now = millis();
    static uint32_t lastPots = now - 2, seenClicks = 0, seenPulses = 0;
    static bool gateWasHeld = false;
    static Controls controls;
    const Mode raw = readMode();
    if (raw != pendingMode) {
        pendingMode = raw;
        modeChangedAt = now;
    }
    if (mode != pendingMode && now - modeChangedAt >= 5) {
        post({CommandType::ClearQueue});
        mode = pendingMode;
        showMode = true;
        modeShownAt = lastActivity = now;
    }
    if (showMode && now - modeShownAt >= 550)
        showMode = false;
    const bool selectChanged = selectButton.update(now);
    const bool errorChanged = errorButton.update(now);
    const uint32_t irq = save_and_disable_interrupts();
    if (selectChanged && !selectButton.held)
        fxPage = !fxPage;
    const bool showFx = fxPage;
    const Effect selectedEffect = effect;
    const uint8_t selectedBank = bank;
    const uint32_t currentClicks = clicks, pulses = gatePulses;
    restore_interrupts(irq);

    if (now - lastPots >= 2) {
        lastPots = now;
        if (sound.update() | fx.update() | speed.update() | pitch.update())
            lastActivity = now;
        controls.speed = potScale(speed.value(), 1, 2);
        controls.pitch = potScale(pitch.value(), 2, 1);
    }
    controls.effect = selectedEffect;
    controls.amount = effectAmount(fx.value(), selectedEffect);
    controls.stutter = errorButton.held;
    publishControls(controls);

    const bool user = selectedBank >= FactoryBanks;
    const uint8_t selection = user ? selectUserSlot(sound.value()) : selectKana(selectedBank, sound.value());
    serviceMidi(now);
    const bool gateHeld = !gpio_get(GatePin);
    const uint32_t newPulses = pulses - seenPulses;
    if (newPulses) {
        Command trigger{CommandType::PanelTrigger, selection, mode};
        if (user)
            trigger.phrase = Editor::slot(selectedBank - FactoryBanks, selection);
        if (!user || trigger.phrase.length) {
            for (uint32_t i = 0; i < std::min<uint32_t>(newPulses, 16); ++i)
                post(trigger);
        }
    }
    if (mode == Mode::Gate && !gateHeld && (gateWasHeld || newPulses))
        post({CommandType::GateOff});
    if (gateHeld || newPulses || gateHeld != gateWasHeld || currentClicks != seenClicks ||
        selectChanged || errorChanged || selectButton.held || controls.stutter || audioBusy())
        lastActivity = now;
    gateWasHeld = gateHeld;
    seenPulses = pulses;
    seenClicks = currentClicks;

    const uint8_t dot = showFx ? Dot : 0;
    const bool sleeping = !controls.stutter && now - lastActivity >= IdleMs;
    if (!user || showMode || showFx || sleeping)
        userDisplay.hide();
    uint8_t glyph;
    if (showMode)
        glyph = ModeGlyphs[unsigned(mode)];
    else if (showFx)
        glyph = EffectGlyphs[unsigned(selectedEffect)];
    else if (user) {
        const uint8_t digit = 1 + selectedBank - FactoryBanks;
        glyph = userDisplay.prefix(now, digit, currentClicks) ? 0x3e : Digits[digit];
    } else
        glyph = Digits[selectedBank + 1];
    if (controls.stutter) {
        draw(glyph | dot, errorBrightness(now));
    } else if (sleeping) {
        draw(1u << ((now / 250) % 6), 25);
    } else {
        draw(glyph | dot, Brightness);
    }
    serviceConsole(selectedBank, selection, controls);
    delayMicroseconds(250);
}
