// SPDX-License-Identifier: MIT
'use strict';

const $ = id => document.getElementById(id);
const bankButtons = [...document.querySelectorAll('.banks button')];
const encoder = new TextEncoder();
const slotsPerBank = 10;
const examples = [
  ['nana korobi ya oki', '七転び八起き',
    'Fall seven times, get up eight.', 'Resilience matters more than avoiding setbacks.'],
  ['ishi no ue ni mo san nen', '石の上にも三年',
    'Three years on a stone.', 'Patience and long-term commitment pay off.'],
  ['keizoku wa chikara nari', '継続は力なり',
    'Continuance is strength.', 'Steady habits beat bursts of effort.'],
  ['shoshin wasureru bekarazu', '初心忘るべからず',
    "Never forget your beginner’s spirit.", 'Keep curiosity and humility as you advance.'],
  ['ichigo ichie', '一期一会',
    'One time, one meeting.', 'Treat every encounter and moment as unrepeatable.'],
  ['saru mo ki kara ochiru', '猿も木から落ちる',
    'Even monkeys fall from trees.', 'Even experts make mistakes.'],
  ['i no naka no kawazu taikai o shirazu', '井の中の蛙大海を知らず',
    'A frog in a well knows nothing of the sea.', 'Don’t mistake a narrow view for the whole world.'],
  ['ashita wa ashita no kaze ga fuku', '明日は明日の風が吹く',
    'Tomorrow’s wind will blow tomorrow.', 'Don’t carry today’s worries into tomorrow.'],
  ['shitashiki naka ni mo reigi ari', '親しき仲にも礼儀あり',
    'Courtesy should be exercised even among intimate relationships.', 'Boundaries and respect keep close bonds healthy.'],
  ['hana yori dango', '花より団子',
    'Dumplings over flowers.', 'Practical substance over showy appearances.'],
  ['kuchi wa wazawai no moto', '口は災いの元',
    'The mouth is the source of disaster.', 'Watch what you say before it causes trouble.'],
].map(([text, japanese, translation, meaning], index) => ({
  text, japanese, translation, meaning,
  bank: Math.floor(index / slotsPerBank),
  slot: index % slotsPerBank,
}));
const banks = bankButtons.map(() => ({
  text: Array(slotsPerBank).fill(''),
  changed: new Set(),
  examples: new Set(),
  examplesRequested: false,
  loaded: false,
}));
let bank = 0;
let slot = 0;
let device = null;
let writable = false;
let busy = false;
let katakana = false;
let kanaGroup = 0;

class SerialLink {
  constructor(port, lost) {
    this.port = port;
    this.lost = lost;
    this.pending = null;
    this.closing = false;
  }

  async open() {
    await this.port.open({ baudRate: 115200 });
    this.reader = this.port.readable.getReader();
    this.writer = this.port.writable.getWriter();
    this.reading = this.read();
  }

  async read() {
    const decoder = new TextDecoder();
    let frame = null;
    try {
      while (true) {
        const { value, done } = await this.reader.read();
        if (done) break;
        for (const char of decoder.decode(value, { stream: true })) {
          if (char === '\x1e') {
            frame = '';
          } else if (char === '\x1f') {
            if (frame?.startsWith('KANA ') && this.pending) {
              const { resolve, timer } = this.pending;
              this.pending = null;
              clearTimeout(timer);
              resolve(frame.slice(5));
            }
            frame = null;
          } else if (frame !== null) {
            frame = frame.length < 512 ? frame + char : null;
          }
        }
      }
    } catch (error) {
      this.reject(error);
    } finally {
      this.reject(new Error('The Talko disconnected.'));
      this.reader.releaseLock();
      if (!this.closing) this.lost();
    }
  }

  reject(error) {
    if (!this.pending) return;
    const { reject, timer } = this.pending;
    this.pending = null;
    clearTimeout(timer);
    reject(error);
  }

  async close() {
    if (this.closing) return;
    this.closing = true;
    if (this.reader) {
      await this.reader.cancel().catch(() => {});
      await this.reading;
    }
    if (this.writer) this.writer.releaseLock();
    await this.port.close().catch(() => {});
  }

  request(command) {
    if (this.pending) throw new Error('The Talko is already handling a request.');
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.reject(new Error('Kanabot did not reply. Check that firmware 0.5 or later is installed.'));
        this.lost();
      }, 3500);
      this.pending = { resolve, reject, timer };
      this.writer.write(encoder.encode('KANA ' + command + '\n')).catch(error => {
        this.reject(error);
        this.lost();
      });
    });
  }
}

function normalized(text) {
  return text.replace(/[\t\r\n]/g, ' ').trim();
}

function hex(text) {
  if (!text) return '-';
  if (!/^[\x20-\x7e]{1,96}$/.test(text))
    throw new Error('Use up to 96 plain romaji characters.');
  return [...encoder.encode(text)].map(byte => byte.toString(16).padStart(2, '0')).join('');
}

function unhex(data) {
  if (data === '-') return '';
  if (!/^(?:[\da-f]{2}){1,96}$/i.test(data)) throw new Error('Invalid slot from the Talko.');
  return String.fromCharCode(...data.match(/../g).map(pair => parseInt(pair, 16)));
}

function message(text, error = false) {
  $('status').textContent = text;
  $('status').classList.toggle('error', error);
}

function showKana(tokens, error = '') {
  const output = $('kana');
  output.textContent = error || tokens.map(code => Kana.glyph(code, katakana)).join(' ') || '—';
  output.lang = error ? 'en' : 'ja';
  output.classList.toggle('error', Boolean(error));
  $('reading').textContent = tokens.join(' · ');
  $('reading').hidden = !tokens.length || Boolean(error);
}

function showLocalKana() {
  const text = normalized(banks[bank].text[slot]);
  const example = examples.find(item => item.text === text.toLowerCase());
  $('proverb').hidden = !example;
  if (example) {
    $('proverb-japanese').textContent = example.japanese;
    $('proverb-translation').textContent = example.translation;
    $('proverb-meaning').textContent = example.meaning;
  }
  try {
    showKana(Kana.sequence(text));
  } catch (error) {
    showKana([], error.message);
  }
}

function insertKana(code) {
  const input = $('romaji');
  const start = input.selectionStart, end = input.selectionEnd;
  const before = input.value.slice(0, start), after = input.value.slice(end);
  const left = before && !/\s$/.test(before) && code !== ',' ? ' ' : '';
  const right = after && !/^\s/.test(after) ? ' ' : '';
  const insert = left + code.toLowerCase() + right;
  if (before.length + insert.length + after.length > input.maxLength) {
    message('Use up to 96 romaji characters in a slot.', true);
    return;
  }
  input.setRangeText(insert, start, end, 'end');
  changeText(input.value);
  input.focus();
}

const groupButtons = Kana.groups.map(({ label }, index) => {
  const button = document.createElement('button');
  button.type = 'button';
  button.textContent = label;
  button.addEventListener('click', () => {
    kanaGroup = index;
    showKeyboard();
  });
  $('kana-groups').append(button);
  return button;
});

function showKeyboard() {
  const rows = Kana.groups[kanaGroup].rows.map(([heading, codes]) => {
    const row = document.createElement('div');
    row.className = 'kana-row';
    const label = document.createElement('h3');
    label.textContent = heading;
    row.append(label);
    for (const code of codes) {
      if (!code) {
        row.append(document.createElement('span'));
        continue;
      }
      const key = document.createElement('button');
      const glyph = document.createElement('span');
      const reading = document.createElement('span');
      key.className = 'kana-key';
      key.type = 'button';
      glyph.className = 'key-glyph';
      glyph.lang = 'ja';
      glyph.textContent = Kana.glyph(code, katakana);
      reading.className = 'key-reading';
      reading.textContent = code.toLowerCase();
      key.append(glyph, reading);
      key.addEventListener('click', () => insertKana(code));
      row.append(key);
    }
    return row;
  });
  $('kana-keys').replaceChildren(...rows);
  groupButtons.forEach((button, index) => button.setAttribute('aria-pressed', kanaGroup === index));
  $('hiragana').setAttribute('aria-pressed', !katakana);
  $('katakana').setAttribute('aria-pressed', katakana);
}

for (const id of ['hiragana', 'katakana']) {
  $(id).addEventListener('click', () => {
    katakana = id === 'katakana';
    showKeyboard();
    showLocalKana();
  });
}
$('pause').addEventListener('click', () => insertKana(','));

function errorMessage(reply) {
  const values = {
    BUSY: 'Wait for playback to finish, or press Stop, then try again.',
    STORAGE: 'This user bank could not be read or saved on the Talko.',
    INCOMPLETE: 'The Talko did not receive all ten slots.',
    PHRASE_LENGTH: 'Use up to 32 kana and pauses in a slot.',
    TEXT: 'Enter a romaji phrase.',
  };
  if (reply.startsWith('ROMAJI ')) return 'Check the romaji at character ' + reply.slice(7) + '.';
  return values[reply] || 'The Talko returned ' + reply + '.';
}

async function request(command, expected) {
  const reply = await device.request(command);
  if (reply.startsWith('ERR ')) throw new Error(errorMessage(reply.slice(4)));
  if (reply !== expected && !reply.startsWith(expected + ' '))
    throw new Error('Unexpected reply from the Talko.');
  return reply.slice(expected.length).trim();
}

function slotNumber(index) {
  return String(index + 1).padStart(2, '0');
}

const slotButtons = Array.from({ length: slotsPerBank }, (_, index) => {
  const entry = document.createElement('li');
  const button = document.createElement('button');
  button.type = 'button';
  for (const [value, className] of [[slotNumber(index), 'slot-number'], ['', 'slot-text'], ['', 'dirty']]) {
    const span = document.createElement('span');
    span.className = className;
    span.textContent = value;
    button.append(span);
  }
  button.addEventListener('click', () => {
    slot = index;
    showSlot();
  });
  entry.append(button);
  $('slots').append(entry);
  return button;
});

function hasDraft(item) {
  return item.changed.size || item.examples.size;
}

function stageExamples() {
  for (const example of examples) {
    const current = banks[example.bank];
    current.text[example.slot] = example.text;
    current.changed.delete(example.slot);
    current.examples.add(example.slot);
    current.examplesRequested = Boolean(device);
  }
}

function reportBank() {
  const current = banks[bank];
  if (device && !writable) {
    message('Connected for preview. User-bank storage is unavailable.', true);
  } else if (current.examples.size) {
    message(device ? 'Examples are ready to preview. Save bank stores them on the Talko.' :
      'Connect your Talko to preview or save the examples.');
  } else if (current.changed.size) {
    message('This bank has unsaved edits.');
  } else {
    message(device && writable ? 'User bank U' + (bank + 1) + ' selected.' :
      'Connect your Talko to preview and save.');
  }
}

let displayedBank = -1;
let bankDisplayTimer;

function showBankDisplay(index) {
  if (index === displayedBank) return;
  const firstBank = displayedBank === -1;
  displayedBank = index;
  clearTimeout(bankDisplayTimer);
  $('bank-display').setAttribute('aria-label', 'Editor bank U' + (index + 1));
  const paths = ['M10 6H42', 'M45 10V39', 'M45 47V76', 'M42 80H10', 'M7 76V47', 'M7 39V10', 'M10 43H42'];
  const digit = [0x06, 0x5b, 0x4f, 0x66, 0x6d][index];
  const draw = mask => $('bank-segments').setAttribute('d', paths.filter((_, bit) => mask & (1 << bit)).join(' '));
  const showPrefix = () => {
    draw(0x3e);
    bankDisplayTimer = setTimeout(() => {
      draw(digit);
      bankDisplayTimer = setTimeout(showPrefix, 1200);
    }, 300);
  };
  if (firstBank) {
    draw(0x3e);
    bankDisplayTimer = setTimeout(() => {
      draw(digit);
      bankDisplayTimer = setTimeout(showPrefix, 900);
    }, 100);
  } else {
    draw(digit);
    bankDisplayTimer = setTimeout(showPrefix, 1000);
  }
}

function paint() {
  showBankDisplay(bank);
  const current = banks[bank];
  const text = normalized(current.text[slot]);
  bankButtons.forEach((button, index) => {
    button.setAttribute('aria-pressed', bank === index);
    button.disabled = busy;
  });
  slotButtons.forEach((button, index) => {
    const [, label, dirty] = button.children;
    const value = current.text[index];
    const changed = current.changed.has(index);
    const example = current.examples.has(index);
    label.textContent = value || 'Empty';
    label.classList.toggle('empty', !value);
    dirty.textContent = changed ? '•' : '';
    button.setAttribute('aria-pressed', slot === index);
    button.setAttribute('aria-label', 'Slot ' + slotNumber(index) + ', ' +
      (value || 'empty') + (changed ? ', unsaved' : example ? ', example' : ''));
    button.disabled = busy;
  });
  $('romaji').disabled = busy;
  $('keyboard-controls').disabled = busy;
  $('connect').disabled = busy;
  $('connect').textContent = device ? 'Disconnect' : 'Connect Talko';
  $('examples').disabled = busy;
  $('read').disabled = busy || !device || !writable;
  $('save').disabled = busy || !device || !writable || !hasDraft(current);
  $('preview').disabled = busy || !device || !text;
  $('stop').disabled = busy || !device;
  $('clear').disabled = busy || !current.text[slot];
}

function showSlot() {
  $('slot-heading').textContent = 'U' + (bank + 1) + ' · Slot ' + slotNumber(slot);
  $('romaji').value = banks[bank].text[slot];
  showLocalKana();
  paint();
}

async function action(work) {
  if (busy) return;
  busy = true;
  paint();
  try {
    await work();
  } catch (error) {
    message(error.message, true);
  } finally {
    busy = false;
    paint();
  }
}

async function readBank(index, mode) {
  const current = banks[index];
  const stored = [];
  for (let i = 0; i < slotsPerBank; i++) {
    stored.push(unhex(await request('READ U' + (index + 1) + ' ' + (i + 1), 'OK SLOT')));
  }
  if (mode === 'device') {
    current.changed.clear();
    current.examples.clear();
    current.examplesRequested = false;
  } else if (mode === 'auto' && !current.examplesRequested) {
    current.examples.clear();
    if (!stored.some(Boolean)) {
      for (const example of examples) {
        if (example.bank !== index || current.changed.has(example.slot)) continue;
        current.text[example.slot] = example.text;
        current.examples.add(example.slot);
      }
    }
  }
  current.text = stored.map((text, i) => {
    if (text === current.text[i]) current.examples.delete(i);
    return current.changed.has(i) || current.examples.has(i) ? current.text[i] : text;
  });
  current.loaded = true;
  if (mode === 'auto' && !current.text[slot] && !current.changed.has(slot)) {
    const first = current.text.findIndex(Boolean);
    if (first >= 0) slot = first;
  }
  showSlot();
  return stored;
}

bankButtons.forEach((button, index) => button.addEventListener('click', () => action(async () => {
  bank = index;
  slot = 0;
  showSlot();
  if (device && writable && !banks[index].loaded) await readBank(index, 'auto');
  reportBank();
})));

function changeText(text) {
  banks[bank].text[slot] = text;
  banks[bank].changed.add(slot);
  banks[bank].examples.delete(slot);
  showLocalKana();
  paint();
}

$('romaji').addEventListener('input', event => changeText(event.target.value));
$('clear').addEventListener('click', () => {
  $('romaji').value = '';
  changeText('');
  $('romaji').focus();
});

function disconnect(link) {
  if (device !== link) return;
  device = null;
  writable = false;
  banks.forEach(item => {
    item.loaded = false;
    item.examplesRequested = false;
  });
  void link.close();
  $('connection').textContent = 'Disconnected';
  showLocalKana();
  paint();
}

$('connect').addEventListener('click', () => action(async () => {
  if (device) {
    disconnect(device);
    message('Disconnected. Unsaved edits are still in this editor.');
    return;
  }
  if (!navigator.serial) throw new Error('Open this editor in desktop Chrome or Edge for USB serial.');
  const port = await navigator.serial.requestPort();
  const link = new SerialLink(port, () => {
    if (device !== link) return;
    disconnect(link);
    if (!busy) message('The Talko disconnected.', true);
  });
  device = link;
  let version, storage;
  try {
    await link.open();
    [version, storage] = (await request('INFO', 'OK INFO')).split(' ');
  } catch (error) {
    disconnect(link);
    throw error;
  }
  writable = storage === 'READY';
  $('connection').textContent = 'Kanabot ' + version;
  if (writable) {
    showLocalKana();
    await readBank(bank, 'auto');
    reportBank();
  } else {
    message('Connected for preview. User-bank storage is unavailable.', true);
    showLocalKana();
  }
}));

$('examples').addEventListener('click', () => {
  const wouldReplaceEdits = examples.some(example => {
    const current = banks[example.bank];
    return current.changed.has(example.slot) && current.text[example.slot] !== example.text;
  });
  if (wouldReplaceEdits && !confirm('Replace the edited example slots in U1 and U2 with the starter proverbs?')) return;
  stageExamples();
  bank = slot = 0;
  showSlot();
  reportBank();
});

$('read').addEventListener('click', () => action(async () => {
  if (hasDraft(banks[bank]) && !confirm('Replace the editor draft with the bank stored on the Talko?')) return;
  await readBank(bank, 'device');
  message('Read U' + (bank + 1) + ' from the Talko.');
}));

$('preview').addEventListener('click', () => action(async () => {
  const phrase = normalized(banks[bank].text[slot]);
  const sequence = await request('PREVIEW ' + hex(phrase), 'OK KANA');
  showKana(sequence.split(' '));
  message('Preview started on the Talko.');
}));

$('stop').addEventListener('click', () => action(async () => {
  await request('STOP', 'OK STOP');
  message('Playback stopped.');
}));

$('save').addEventListener('click', () => action(async () => {
  const name = 'U' + (bank + 1);
  const current = banks[bank];
  const stored = await readBank(bank, 'draft');
  if (!hasDraft(current)) {
    message(name + ' already matches the Talko.');
    return;
  }
  const overwrites = [...current.examples].filter(index => stored[index]);
  if (overwrites.length && !confirm('Replace the saved phrases in ' + name + ' slot' +
      (overwrites.length > 1 ? 's ' : ' ') + overwrites.map(slotNumber).join(', ') + ' with examples?')) return;
  const text = current.text.map(normalized);
  await request('BEGIN ' + name, 'OK BEGIN');
  for (let i = 0; i < text.length; i++) {
    try {
      await request('PUT ' + name + ' ' + (i + 1) + ' ' + hex(text[i]), 'OK PUT');
    } catch (error) {
      slot = i;
      showSlot();
      throw new Error('Slot ' + slotNumber(i) + '. ' + error.message);
    }
  }
  await request('SAVE ' + name, 'OK SAVE');
  for (let i = 0; i < text.length; i++) {
    const restored = unhex(await request('READ ' + name + ' ' + (i + 1), 'OK SLOT'));
    if (restored !== text[i]) throw new Error('The saved bank did not match the editor.');
  }
  current.text = text;
  current.changed.clear();
  current.examples.clear();
  current.examplesRequested = false;
  showSlot();
  message('Saved and verified ' + name + ' on the Talko.');
}));

window.addEventListener('beforeunload', event => {
  if (!banks.some(item => item.changed.size)) return;
  event.preventDefault();
  event.returnValue = '';
});

stageExamples();
showKeyboard();
showSlot();
reportBank();
