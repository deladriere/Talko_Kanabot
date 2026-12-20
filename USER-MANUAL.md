# Talko 2 Kanabot user manual

Kanabot 1.0 gives your Talko 2 a Japanese robot voice. Play the factory kana or save your own romaji phrases.

## Install Kanabot

Disconnect any editor or serial monitor. Open the [Talko App Store](https://www.polaxis.be/talko-alternative-firmwares/), find **Talko 2 Kanabot**, and choose **Install**. Follow the installer to select the RPI-RP2 drive. Talko restarts and says “Kanabot version, ichi ten zero.”

For manual installation, get the UF2 from the [GitHub release](https://github.com/deladriere/Talko_Kanabot/releases/latest). Hold BOOTSEL, press and release RESET, then release BOOTSEL. Copy the UF2 to RPI-RP2.

## Play a sound

Turn the encoder to select a bank. Turn SOUND to choose a kana, then press SPEAK or send a gate to GATE IN. Start with PITCH and SPEED at noon and FX fully left.

## Factory banks

| Bank | Row | SOUND positions, left to right |
| --- | --- | --- |
| 1 | Vowels | あ a · い i · う u · え e · お o |
| 2 | K | か ka · き ki · く ku · け ke · こ ko |
| 3 | S | さ sa · し shi · す su · せ se · そ so |
| 4 | T | た ta · ち chi · つ tsu · て te · と to |
| 5 | N | な na · に ni · ぬ nu · ね ne · の no |
| 6 | H | は ha · ひ hi · ふ fu · へ he · ほ ho |
| 7 | M | ま ma · み mi · む mu · め me · も mo |
| 8 | R | ら ra · り ri · る ru · れ re · ろ ro |
| 9 | Y, W and final n | や ya · ゆ yu · よ yo · わ wa · を wo · ん nn |

The panel gives direct access to these 46 sounds. The romaji editor can access all 104 kana, including voiced and contracted sounds.

## User banks

Turn the encoder past bank 9 to reach U1 through U5. A flashing U followed by a digit identifies a user bank. Each bank holds ten slots. SOUND selects slot 01 fully left and slot 10 fully right. An empty slot is silent.

## Save a phrase

Open the [Kanabot romaji editor](https://deladriere.github.io/Talko_Kanabot/GUI/) in desktop Chrome or Edge. Connect Talko by USB, click **Connect Talko**, and select **Talko 2 Kanabot 1.0**. Choose a bank and slot, then type romaji such as `arigato`. The red display follows the editor’s selected bank. The editor shows the matching kana, and you can enter sounds with the kana keyboard.

The editor comes with example phrases. A bank with saved phrases shows those when you connect. Use **Load examples** to bring the examples back into the editor.

Click **Preview on Talko** to hear the full line, then **Save bank** to store your changes on the module. Each slot can hold up to 32 kana or pauses and 96 characters. Use **Read bank** to reload the saved slots.

## Choose a playback mode

The MODE switch selects the playback mode, including at startup. Set it to **S** to play a complete saved sentence with one gate.

- **S · Speak** plays the whole sound or sentence. If several gates arrive while it is speaking, Talko plays the most recent selection once the current sentence finishes.
- **G · Gate** starts the current selection on each gate. Releasing the gate cuts playback.
- **q · Queue** plays triggers in the order they arrive, with room for 16 waiting triggers.

## Serial kana labels

Talko sends a romaji label over USB serial as each kana plays. It sends `STOP` when playback ends. For example, playing `arigato` sends these lines:

```text
A
RI
GA
TO
STOP
```

Connect to **Talko 2 Kanabot 1.0** at 115200 baud. Disconnect the romaji editor before opening the same port in Console or a serial monitor.

## Shape the voice

PITCH ranges from two octaves down to one octave up. SPEED runs from half speed to four times the original speed. Tap the encoder to open the FX page, turn it to pick an effect, and use the FX knob to set the amount. Tap the encoder again to return to bank selection.

- **r** Rise lifts the end of each kana. **A** Accent Morph bends pitch across the phrase. **S** Vowel Stretch holds each vowel longer.
- **d** Dalek adds ring modulation. **H** Reverb adds a tail. **G** Growl thickens the voice.
- **C** Chord adds a fifth and then an octave. **o** Tremolo modulates volume. **b** Bend changes the vowel timbre.

Hold **ERROR** during speech to jump around inside each syllable while keeping the syllables in order. Hold ERROR after a phrase to loop the most recent speech. SPEED sets the rhythm. With Chord selected, ERROR adds a regular pulse and keeps the recorded pitch. With the other effects, PITCH shifts the fragments and FX adds grit.

The firmware uses the original kana frames and LPC renderer from [ufotone’s Kanabot](https://github.com/ufotone/Kanabot). The [Kanabot source repository](https://github.com/deladriere/Talko_Kanabot) has build details and credits.
