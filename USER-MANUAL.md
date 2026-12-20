# Talko 2 Kanabot user manual

Kanabot 1.0 gives your Talko 2 a Japanese robot voice. Play the factory kana or save your own romaji phrases.

## Install Kanabot

Disconnect any editor or serial monitor. Open the [Talko App Store](https://www.polaxis.be/talko-alternative-firmwares/), find **Talko 2 Kanabot**, and choose **Install**. Follow the installer to select the RPI-RP2 drive. Talko restarts and says “Kanabot version, ichi ten zero.”

For manual installation, get the UF2 from the [GitHub release](https://github.com/deladriere/Talko_Kanabot/releases/latest). Hold BOOTSEL, press and release RESET, then release BOOTSEL. Copy the UF2 to RPI-RP2.

## Play a sound

Turn the encoder to select a bank. Banks 1 to 9 hold the factory kana. Bank 1 holds the vowels A, I, U, E and O. Turn SOUND to choose a kana, then press SPEAK or send a gate to GATE IN. Start with PITCH and SPEED at noon and FX fully left.

Turn the encoder past bank 9 to reach U1 through U5. A flashing U followed by a digit identifies a user bank. Each bank holds ten slots. SOUND selects slot 1 fully left and slot 10 fully right. An empty slot is silent.

## Save a phrase

Open the [Kanabot romaji editor](https://deladriere.github.io/Talko_Kanabot/GUI/) in desktop Chrome or Edge. Connect Talko by USB, click **Connect Talko**, and select **Talko 2 Kanabot 1.0**. Choose a bank and slot, then type romaji such as `arigato`. The red display follows the editor’s selected bank. The editor shows the matching kana, and you can enter sounds with the kana keyboard.

The editor opens with ten Japanese proverbs in **U1** and one in **U2 slot 1**. When you connect, a bank with saved phrases shows those phrases. An empty bank shows its starter examples if it has any. Select a proverb to see its Japanese text and English meaning. **Load examples** brings the proverbs back into the editor. Choose **Save bank** to store the selected bank on Talko. The editor asks before an example replaces an occupied slot.

Click **Preview on Talko** to hear the full line, then **Save bank** to store your changes on the module. Each slot can hold up to 32 kana or pauses and 96 characters. Use **Read bank** to reload the saved slots.

## Choose a playback mode

The MODE switch selects the playback mode, including at startup. Set it to **S** to play a complete saved sentence with one gate.

- **S · Speak** plays the whole sound or sentence. If several gates arrive while it is speaking, Talko plays the most recent selection once the current sentence finishes.
- **G · Gate** starts the current selection on each gate. Releasing the gate cuts playback.
- **q · Queue** plays triggers in the order they arrive, with room for 16 waiting triggers.

## Shape the voice

PITCH ranges from two octaves down to one octave up. SPEED runs from half speed to four times the original speed. Tap the encoder to open the FX page, turn it to pick an effect, and use the FX knob to set the amount. Tap the encoder again to return to bank selection.

- **r** Rise lifts the end of each kana. **A** Accent Morph bends pitch across the phrase. **S** Vowel Stretch holds each vowel longer.
- **d** Dalek adds ring modulation. **H** Reverb adds a tail. **G** Growl thickens the voice.
- **C** Chord adds a fifth and then an octave. **o** Tremolo modulates volume. **b** Bend changes the vowel timbre.

Hold **ERROR** during speech to jump around inside each syllable while keeping the syllables in order. Hold ERROR after a phrase to loop the most recent speech. SPEED sets the rhythm. With Chord selected, ERROR adds a regular pulse and keeps the recorded pitch. With the other effects, PITCH shifts the fragments and FX adds grit.

The firmware uses the original kana frames and LPC renderer from [ufotone’s Kanabot](https://github.com/ufotone/Kanabot). The [Kanabot source repository](https://github.com/deladriere/Talko_Kanabot) has build details and credits.
