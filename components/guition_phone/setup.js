(() => {
  'use strict';
  const el = id => document.getElementById(id);
  const key = el('key'), check = el('verified'), send = el('send'), timer = el('timer');
  let token = location.hash.slice(1);
  history.replaceState(null, '', '/');
  let interval, deadline = 0, sending = false;

  function finish(title, message, receipt = '') {
    clearInterval(interval);
    token = key.value = '';
    check.checked = false;
    key.disabled = send.disabled = timer.hidden = el('details').hidden = true;
    el('title').textContent = title;
    el('message').textContent = message;
    el('result').textContent = receipt;
    el('result').hidden = !receipt;
  }
  function expired() {
    finish('등록 시간이 끝났습니다', '기기에서 새 QR 코드를 열고 다시 스캔해 주세요.');
  }

  // Requests are limited to this exact HTTPS origin. Disallow redirects
  // (including 307/308) and never send the token in a query parameter.
  async function post(path, body) {
    const controller = new AbortController();
    const cancel = setTimeout(() => controller.abort(), 12000);
    try {
      const res = await fetch(path, {
        method: 'POST', credentials: 'omit', cache: 'no-store', mode: 'same-origin',
        redirect: 'error', signal: controller.signal, body,
        headers: {'Content-Type': 'application/octet-stream'}
      });
      if (!res.ok) throw new Error();
      return await res.text();
    } finally {
      clearTimeout(cancel);
    }
  }

  function tick() {
    const seconds = Math.ceil((deadline - Date.now()) / 1000);
    if (seconds < 1) return expired();
    timer.textContent = Math.floor(seconds / 60) + ':' + String(seconds % 60).padStart(2, '0');
    timer.classList.toggle('warn', seconds < 30);
  }

  function update() {
    if (!check.checked) key.value = '';
    key.disabled = !check.checked || sending;
    const n = key.value.length;
    const invalid = /[^!-~]/.test(key.value);
    el('count').textContent = n + ' / 511';
    el('notice').textContent = invalid ? '공백과 한글은 사용할 수 없습니다.' :
      n > 511 ? '최대 511자까지 입력할 수 있습니다.' :
      n > 0 && n < 16 ? '키를 끝까지 붙여넣어 주세요.' : '';
    send.disabled = key.disabled || invalid || n < 16 || n > 511;
  }

  async function submit() {
    if (sending || !token || send.disabled) return;
    if (Date.now() >= deadline) return expired();
    sending = true;
    clearInterval(interval);
    send.textContent = '전송 중…';
    key.disabled = check.disabled = send.disabled = true;
    const receipt = '•••• ' + key.value.slice(-4) + ' · ' + key.value.length + '자';
    try {
      const transfer = post('/key', token + key.value);
      key.value = token = '';
      await transfer;
      finish('기기에서 승인해 주세요', '아래 끝 네 글자와 길이가 기기 화면과 일치하면 저장을 눌러 주세요.', receipt);
    } catch {
      finish('기기 화면을 확인해 주세요', '승인 요청이 보이지 않으면 새 QR 코드를 스캔해 다시 시도하세요.');
    }
  }

  check.addEventListener('change', update);
  key.addEventListener('input', update);
  key.addEventListener('keydown', e => { if (e.key === 'Enter') submit(); });
  send.addEventListener('click', submit);
  window.addEventListener('pagehide', expired);

  async function open() {
    if (location.protocol !== 'https:' || !/^[a-f0-9]{32}$/.test(token)) return expired();
    const start = Date.now();
    try {
      const seconds = Number(await post('/session', token));
      if (!Number.isInteger(seconds) || seconds < 1 || seconds > 300 || !token) return expired();
      deadline = start + 1000 * seconds;
      el('title').textContent = 'API 키 등록';
      el('message').textContent = '인증서 지문을 확인한 후 API 키를 붙여넣어 주세요.';
      check.checked = false;
      timer.hidden = el('details').hidden = false;
      update();
      interval = setInterval(tick, 1000);
      tick();
    } catch {
      finish('기기에 연결할 수 없습니다', '같은 Wi-Fi에 연결하고 기기에서 새 QR 코드를 스캔해 주세요.');
    }
  }
  open();
})();
