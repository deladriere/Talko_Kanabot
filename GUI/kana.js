// SPDX-License-Identifier: MIT
'use strict';

const Kana = (() => {
  const groups = [
    { label: 'Basic', rows: [
      ['Vowels', 'A:あ I:い U:う E:え O:お'],
      ['K', 'KA:か KI:き KU:く KE:け KO:こ'],
      ['S', 'SA:さ SHI:し SU:す SE:せ SO:そ'],
      ['T', 'TA:た CHI:ち TSU:つ TE:て TO:と'],
      ['N', 'NA:な NI:に NU:ぬ NE:ね NO:の'],
      ['H', 'HA:は HI:ひ FU:ふ HE:へ HO:ほ'],
      ['M', 'MA:ま MI:み MU:む ME:め MO:も'],
      ['Y', 'YA:や - YU:ゆ - YO:よ'],
      ['R', 'RA:ら RI:り RU:る RE:れ RO:ろ'],
      ['W', 'WA:わ - - - WO:を'],
      ['Final', 'NN:ん'],
    ] },
    { label: 'Voiced & semi-voiced', rows: [
      ['G', 'GA:が GI:ぎ GU:ぐ GE:げ GO:ご'],
      ['Z', 'ZA:ざ JI:じ ZU:ず ZE:ぜ ZO:ぞ'],
      ['D', 'DA:だ DI:ぢ DU:づ DE:で DO:ど'],
      ['B', 'BA:ば BI:び BU:ぶ BE:べ BO:ぼ'],
      ['P', 'PA:ぱ PI:ぴ PU:ぷ PE:ぺ PO:ぽ'],
    ] },
    { label: 'Contracted', rows: [
      ['KY', 'KYA:きゃ KYU:きゅ KYO:きょ'],
      ['GY', 'GYA:ぎゃ GYU:ぎゅ GYO:ぎょ'],
      ['SH', 'SHA:しゃ SHU:しゅ SHO:しょ'],
      ['J', 'JA:じゃ JU:じゅ JO:じょ'],
      ['CH', 'CHA:ちゃ CHU:ちゅ CHO:ちょ'],
      ['NY', 'NYA:にゃ NYU:にゅ NYO:にょ'],
      ['HY', 'HYA:ひゃ HYU:ひゅ HYO:ひょ'],
      ['BY', 'BYA:びゃ BYU:びゅ BYO:びょ'],
      ['PY', 'PYA:ぴゃ PYU:ぴゅ PYO:ぴょ'],
      ['MY', 'MYA:みゃ MYU:みゅ MYO:みょ'],
      ['RY', 'RYA:りゃ RYU:りゅ RYO:りょ'],
    ] },
  ];
  const hiragana = new Map();
  for (const group of groups) {
    group.rows = group.rows.map(([heading, row]) => [heading, row.split(' ').map(entry => {
      if (entry === '-') return null;
      const [code, glyph] = entry.split(':');
      hiragana.set(code, glyph);
      return code;
    })]);
  }
  const sounds = new Map([...hiragana.keys()].map(code => [code, code]));
  for (const [alias, code] of Object.entries({
    SI: 'SHI', TI: 'CHI', TU: 'TSU', HU: 'FU', ZI: 'JI',
    SYA: 'SHA', SYU: 'SHU', SYO: 'SHO', TYA: 'CHA', TYU: 'CHU', TYO: 'CHO',
    JYA: 'JA', JYU: 'JU', JYO: 'JO', ZYA: 'JA', ZYU: 'JU', ZYO: 'JO',
  })) sounds.set(alias, code);

  function glyph(code, katakana = false) {
    if (code === '/') return '／';
    const value = hiragana.get(code) || code;
    return katakana ? value.replace(/[ぁ-ゖ]/g, c => String.fromCharCode(c.charCodeAt(0) + 0x60)) : value;
  }

  function vowel(char) { return /^[AIUEO]$/.test(char || ''); }

  // This follows src/romaji.cpp. The device validates the draft again when
  // previewing or saving, and reports what it actually plays.
  function sequence(input) {
    if (input.length > 96) throw new Error('Use up to 96 plain romaji characters.');
    const text = input.replace(/[a-z]/g, char => char.toUpperCase());
    const tokens = [];
    let hasSound = false;
    for (let index = 0; index < text.length;) {
      const first = text[index], second = text[index + 1], third = text[index + 2];
      if (first === ' ') {
        index++;
        continue;
      }
      let token;
      let used = 1;
      if (/[,.!?]/.test(first)) {
        if (!hasSound || tokens.at(-1) === '/') {
          index++;
          continue;
        }
        token = '/';
      } else if (first === 'N' && second === "'") {
        token = 'NN';
        used = 2;
      } else if (first === 'N' && second === 'N') {
        token = 'NN';
        used = vowel(third) || third === 'Y' ? 1 : 2;
      } else if (first === 'N' && !vowel(second) && second !== 'Y') {
        token = 'NN';
      } else if (/^[A-Z]$/.test(first) && !vowel(first) &&
                 (first === second || (first === 'T' && second === 'C'))) {
        token = '/';
      } else {
        for (used = Math.min(3, text.length - index); used > 0; used--) {
          token = sounds.get(text.slice(index, index + used));
          if (token) break;
        }
      }
      if (!token) throw new Error('Check the romaji at character ' + (index + 1) + '.');
      if (tokens.length === 32) throw new Error('Use up to 32 kana and pauses in a slot.');
      tokens.push(token);
      hasSound ||= token !== '/';
      index += used;
    }
    if (!hasSound && input) throw new Error('Check the romaji at character 1.');
    return tokens;
  }

  return { groups, glyph, sequence };
})();

if (typeof module !== 'undefined') module.exports = Kana;
