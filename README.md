# Talko 2 Kanabot

Kanabot is a Japanese robot voice for the Polaxis Talko 2. It brings the 104 LPC kana from ufotone’s Kanabot to the RP2040, with nine factory banks, USB MIDI, and five user banks for a total of 50 saved romaji phrases.

[Install from the Talko App Store](https://www.polaxis.be/talko-alternative-firmwares/) · [User manual](https://www.polaxis.be/talko-kanabot-user-manual/) · [Open the romaji editor](https://deladriere.github.io/Talko_Kanabot/GUI/)

## Play and edit

Turn the encoder to choose a bank and SOUND to select a kana or saved phrase. The MODE switch selects Speak, Gate or Queue. Press the encoder to select one of nine effects, including Chord and Vowel Stretch. ERROR works with recorded syllables and keeps their order.

Open the romaji editor in desktop Chrome or Edge. It shows the kana as you type, previews a phrase over USB, and saves banks on the device. U1 and U2 include eleven Japanese proverb drafts. On connection, a populated bank shows the phrases stored on the Talko. **Load examples** brings back the proverb drafts.

## Build

The [PlatformIO configuration](platformio.ini) targets the RP2040 at 133 MHz with Arduino-Pico, Adafruit TinyUSB and a 64 KiB LittleFS partition.

```sh
pio run
```

The build produces `.pio/build/pico/firmware.uf2`. The [GitHub release](https://github.com/deladriere/Talko_Kanabot/releases/latest) contains the versioned UF2 and SHA-256 checksum.

## Firmware and interfaces

- `src/kanabot/` contains the kana frames, gains and LPC voice. The renderer runs at 12 kHz and interpolates to 24 kHz. The RP2040 build uses a fixed-point 16-coefficient lattice. Formant, excitation and timing effects run around the original frame data.
- `src/player.cpp` handles phrase playback and ERROR, with output effects in `src/output_fx.h`. ERROR retains up to 2.73 seconds of recent audio.
- `src/audio.cpp` runs the renderer on core 1. Core 0 handles USB, panel input, and the 96 kHz PWM output on GPIO 1. GATE is GPIO 2, ERROR is GPIO 0, and the encoder is GPIO 3, 4 and 13.
- `src/user_banks.cpp` handles the editor protocol. The 64 KiB LittleFS partition stores `/kana-U1.bank` through `/kana-U5.bank`. Each bank holds ten slots of up to 96 ASCII characters and 32 kana or pauses. Saves read back a complete bank transaction.
- USB MIDI note-on triggers a kana on any channel. CC18 selects MIDI bank 1 below 64 and bank 2 at 64 or above. See the [original MIDI map][midi-map].
- USB serial at 115200 baud emits romaji labels and `STOP` on playback. Send `?` for diagnostics or `RS SAM US` for the optional Console mouth stream. The editor sends `KANA <command>` followed by LF and receives replies enclosed by RS and US. [The editor source](GUI/editor.js) shows the request and response format.

## Host checks

```sh
c++ -std=c++17 -O2 -Wall -Wextra -DKANABOT_FIXED_POINT -DKANABOT_HALF_RATE \
  -Isrc tests/host.cpp src/player.cpp src/romaji.cpp -o /tmp/talko-kanabot-host
/tmp/talko-kanabot-host
```

## Credits and licenses

**ufotone** created the original [Kanabot][upstream] for the KORG drumlogue. Its kana frames, per-kana gain table and LPC renderer are the foundation of this port. The original source is pinned to commit `b8af5e2` and retains [ufotone’s MIT notice](licenses/Kanabot-MIT.txt).

**Jean-Luc Deladrière / Polaxis** adapted Kanabot for Talko 2 and developed the panel controls, effects, phrase storage and romaji editor. The Talko port uses the [MIT License](LICENSE). See [third-party notices](THIRD_PARTY_NOTICES.md) for bundled components and their licenses.

[upstream]: https://github.com/ufotone/Kanabot/tree/b8af5e255f3a6f1f875fa7095e9ac2bb2995b019
[midi-map]: https://github.com/ufotone/Kanabot/blob/b8af5e255f3a6f1f875fa7095e9ac2bb2995b019/docs/midi-map.csv
