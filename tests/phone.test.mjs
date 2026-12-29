// Synthetic QR and mocked browser. No network, credentials, timers or device.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {runInNewContext} from 'node:vm';

const load = name => readFileSync(new URL('../components/guition_phone/setup.' + name, import.meta.url), 'utf8');
const html = load('html'), script = load('js');
const token = '0123456789abcdef'.repeat(2), key = 'example-only-1234';
const noop = () => {};

async function open(fragment, {protocol = 'https:', seconds = 300, fail} = {}) {
  const requests = [];
  const fields = {};
  for (const [, tag, id] of html.matchAll(/(<[^>]* id="(\w+)"[^>]*>)/g)) {
    fields[id] = {
      hidden: tag.includes(' hidden'), disabled: tag.includes(' disabled'), value: '',
      classList: {toggle: noop},
      addEventListener(event, fn) { this[event] = fn; },
      setAttribute(name, value) { this[name] = value; }
    };
  }
  const document = {documentElement: {}, getElementById: id => fields[id]};
  const location = {protocol, hash: '#' + fragment};
  const window = {addEventListener(event, fn) { this[event] = fn; }};
  let tick, now = 0;
  runInNewContext(script, {
    document, window, location, AbortController, Date: {now: () => now},
    history: {replaceState(_state, _title, url) { location.hash = ''; location.path = url; }},
    setTimeout: noop, clearTimeout: noop, setInterval(fn) { tick = fn; }, clearInterval: noop,
    async fetch(path, options) {
      requests.push({path, options, hash: location.hash});
      return {ok: fail !== path, text: async () => path === '/session' ? String(seconds) : ''};
    },
  });
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(location.path, '/');
  assert.equal(location.hash, '');
  return {fields, document, requests, window, advance(ms) { now += ms; tick(); }};
}

for (const [suffix, lang, title, confirm] of [
  ['', 'ko', 'API 키 등록', '기기에서 승인해 주세요'],
  ['.en', 'en', 'Set up your API key', 'Confirm on your device'],
  ['.ja', 'ja', 'API キーの登録', 'デバイスで承認してください'],
  ['.zh', 'zh-Hans', '设置 API 密钥', '请在设备上确认'],
  ['.es', 'es', 'Configura tu clave de API', 'Confirma en el dispositivo'],
]) {
  test(lang + ' verifies the fingerprint gate, validation, POST bodies and receipt', async () => {
    const {fields: f, document, requests} = await open(token + suffix);
    assert.equal(document.documentElement.lang, lang);
    assert.equal(document.title, title + ' · OpenAI Live');
    assert.equal(f.title.textContent, title);
    assert.equal(f.details.hidden, false);
    assert.equal(f.key.disabled, true);
    assert.equal(f.send.disabled, true);
    assert.match(f.fingerprint.textContent, /SHA-256/);
    for (const label of [f.timer['aria-label'], f.key.placeholder, f.keyLabel.textContent,
                         f.send.textContent, f.fallback.textContent, f.privacy.textContent]) {
      assert.ok(label);
      if (lang !== 'ko') assert.doesNotMatch(label, /[가-힣]/);
    }
    f.verified.checked = true;
    f.verified.change();
    assert.equal(f.key.disabled, false);
    for (const value of ['abc', 'a'.repeat(512), key + ' ', key + '日']) {
      f.key.value = value;
      f.key.input();
      assert.ok(f.notice.textContent);
      assert.equal(f.send.disabled, true);
    }
    f.key.value = key;
    f.key.input();
    assert.equal(f.send.disabled, false);
    await f.send.click();
    assert.deepEqual(requests.map(r => [r.path, r.options.body]), [['/session', token], ['/key', token + key]]);
    for (const {options, hash} of requests) {
      assert.equal(hash, '');
      assert.equal(options.method, 'POST');
      assert.equal(options.mode, 'same-origin');
      assert.equal(options.redirect, 'error');
      assert.equal(options.credentials, 'omit');
      assert.equal(options.cache, 'no-store');
      assert.equal(options.headers['Content-Type'], 'application/octet-stream');
    }
    assert.equal(f.key.value, '');
    assert.equal(f.details.hidden, true);
    assert.equal(f.title.textContent, confirm);
    assert.match(f.result.textContent, /^•••• 1234 · 17/);
    assert.ok(!f.result.textContent.includes(key));
  });
}

test('invalid fragments and non-HTTPS pages never post', async () => {
  for (const fragment of ['', token + '.de', token + '.en.js', token.slice(1) + '.es', 'z'.repeat(32) + '.ja']) {
    assert.equal((await open(fragment)).requests.length, 0);
  }
  assert.equal((await open(token + '.en', {protocol: 'http:'})).requests.length, 0);
});

test('expiry, failed session and page exit clear the form in the selected language', async () => {
  const expired = await open(token + '.zh');
  assert.equal(expired.fields.timer.textContent, '5:00');
  expired.advance(300000);
  assert.equal(expired.fields.title.textContent, '设置已超时');
  assert.equal(expired.fields.details.hidden, true);
  const failed = await open(token + '.es', {fail: '/session'});
  assert.equal(failed.fields.title.textContent, 'No se pudo conectar al dispositivo');
  const {fields, window, requests} = await open(token + '.ja');
  fields.verified.checked = true;
  fields.verified.change();
  fields.key.value = key;
  fields.key.input();
  window.pagehide();
  await fields.send.click();
  assert.equal(fields.title.textContent, '登録時間が切れました');
  assert.equal(fields.key.value, '');
  assert.equal(fields.details.hidden, true);
  assert.equal(requests.length, 1);
});

test('failed key transfer clears the input and cannot be retried with the same token', async () => {
  const {fields, requests} = await open(token + '.en', {fail: '/key'});
  fields.verified.checked = true;
  fields.verified.change();
  fields.key.value = key;
  fields.key.input();
  await fields.send.click();
  await fields.send.click();
  assert.equal(fields.title.textContent, 'Check the device screen');
  assert.equal(fields.key.value, '');
  assert.equal(fields.result.hidden, true);
  assert.equal(requests.length, 2);
});
