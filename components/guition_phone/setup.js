(() => {
  'use strict';
  const el = id => document.getElementById(id);
  const key = el('key'), check = el('verified'), send = el('send'), timer = el('timer');
  let token = location.hash.slice(1);
  history.replaceState(null, '', '/');
  // Original QR codes contain only the token. Strip only a recognized
  // language hint before the normal token check and either POST.
  let language = 'ko';
  if (/^\.(en|ja|zh|es)$/.test(token.slice(32))) {
    language = token.slice(33);
    token = token.slice(0, 32);
  }
  const text = {
    ko: {
      title: 'API 키 등록', checking: '기기 확인 중', time: '남은 시간',
      message: '인증서 지문을 확인한 후 API 키를 붙여넣어 주세요.',
      fingerprint: '브라우저의 인증서 SHA-256 지문이 기기 화면과 일치합니다.',
      fallback: '지문이 다르거나 확인할 수 없다면 기기에서 직접 입력해 주세요.',
      keyLabel: 'OpenAI API 키', placeholder: 'API 키 붙여넣기', send: '기기로 보내기',
      privacy: '등록 페이지는 키를 기기로만 전송합니다. 저장하려면 기기에서 승인이 필요합니다.',
      invalid: '공백 없이 영문, 숫자, ASCII 기호만 입력해 주세요.',
      long: '최대 511자까지 입력할 수 있습니다.', short: '키를 끝까지 붙여넣어 주세요.',
      sending: '전송 중…', unit: '자',
      confirm: '기기에서 승인해 주세요',
      compare: '아래 끝 네 글자와 길이가 기기 화면과 일치하면 저장을 눌러 주세요.',
      check: '기기 화면을 확인해 주세요',
      retry: '승인 요청이 보이지 않으면 새 QR 코드를 스캔해 다시 시도하세요.',
      expired: '등록 시간이 끝났습니다', rescan: '기기에서 새 QR 코드를 열고 다시 스캔해 주세요.',
      offline: '기기에 연결할 수 없습니다', reconnect: '같은 Wi-Fi에 연결하고 기기에서 새 QR 코드를 스캔해 주세요.'
    },
    en: {
      title: 'Set up your API key', checking: 'Checking the device…', time: 'Time remaining',
      message: 'Verify the certificate fingerprint before pasting your API key.',
      fingerprint: 'The SHA-256 certificate fingerprint in my browser matches the one on the device.',
      fallback: 'If they differ or you cannot verify the fingerprint, enter the key directly on the device.',
      keyLabel: 'OpenAI API key', placeholder: 'Paste your API key', send: 'Send to device',
      privacy: 'This page sends the key only to your device. You must approve it there to save it.',
      invalid: 'Use only ASCII letters, numbers and symbols without spaces.',
      long: 'The limit is 511 characters.', short: 'Paste the entire key.',
      sending: 'Sending…', unit: ' characters',
      confirm: 'Confirm on your device',
      compare: 'Save the key only if the last four characters and length below match the device screen.',
      check: 'Check the device screen',
      retry: 'If there is no confirmation request, scan a new QR code and try again.',
      expired: 'Setup timed out', rescan: 'Open a new QR code on the device and scan it.',
      offline: 'Cannot connect to the device', reconnect: 'Join the same Wi-Fi network and scan a new QR code on the device.'
    },
    ja: {
      title: 'API キーの登録', checking: 'デバイスを確認中…', time: '残り時間',
      message: '証明書のフィンガープリントを確認してから API キーを貼り付けてください。',
      fingerprint: 'ブラウザの証明書の SHA-256 フィンガープリントがデバイスの表示と一致しています。',
      fallback: '一致しない場合や確認できない場合は、デバイスでキーを直接入力してください。',
      keyLabel: 'OpenAI API キー', placeholder: 'API キーを貼り付け', send: 'デバイスに送信',
      privacy: 'キーの送信先はこのデバイスだけです。保存にはデバイスでの承認が必要です。',
      invalid: '空白を除く半角英数字と ASCII 記号のみ入力できます。',
      long: '511 文字以内で入力してください。', short: 'キー全体を貼り付けてください。',
      sending: '送信中…', unit: ' 文字',
      confirm: 'デバイスで承認してください',
      compare: '以下の末尾 4 文字と文字数がデバイスの表示と一致する場合のみ保存してください。',
      check: 'デバイスの画面を確認してください',
      retry: '承認リクエストが表示されない場合は、新しい QR コードを読み取って再度お試しください。',
      expired: '登録時間が切れました', rescan: 'デバイスに新しい QR コードを表示して読み取ってください。',
      offline: 'デバイスに接続できません', reconnect: '同じ Wi-Fi に接続し、デバイスで新しい QR コードを表示して読み取ってください。'
    },
    zh: {
      title: '设置 API 密钥', checking: '正在检查设备…', time: '剩余时间',
      message: '请先核对证书指纹，再粘贴 API 密钥。',
      fingerprint: '浏览器中的 SHA-256 证书指纹与设备屏幕上的指纹一致。',
      fallback: '如果指纹不一致或无法核对，请直接在设备上输入密钥。',
      keyLabel: 'OpenAI API 密钥', placeholder: '粘贴 API 密钥', send: '发送到设备',
      privacy: '此页面仅将密钥发送到你的设备。你需要在设备上确认才能保存密钥。',
      invalid: '只能输入英文字母、数字和 ASCII 符号，不能包含空格。',
      long: '最多可输入 511 个字符。', short: '请粘贴完整的密钥。',
      sending: '正在发送…', unit: ' 个字符',
      confirm: '请在设备上确认',
      compare: '请核对以下密钥末尾的 4 个字符和总长度。仅在两者都与设备屏幕上的信息一致时保存。',
      check: '请查看设备屏幕',
      retry: '如果未看到确认请求，请扫描新的二维码后重试。',
      expired: '设置已超时', rescan: '请在设备上打开新的二维码并扫描。',
      offline: '无法连接到设备', reconnect: '请连接到与设备相同的 Wi-Fi 网络，然后扫描设备上的新二维码。'
    },
    es: {
      title: 'Configura tu clave de API', checking: 'Verificando el dispositivo…', time: 'Tiempo restante',
      message: 'Verifica la huella del certificado antes de pegar tu clave de API.',
      fingerprint: 'La huella SHA-256 del certificado en mi navegador coincide con la que muestra el dispositivo.',
      fallback: 'Si no coinciden o no puedes verificar la huella, introduce la clave directamente en el dispositivo.',
      keyLabel: 'Clave de API de OpenAI', placeholder: 'Pega tu clave de API', send: 'Enviar al dispositivo',
      privacy: 'Esta página solo envía la clave a tu dispositivo. Para guardarla, debes confirmarla allí.',
      invalid: 'Usa solo letras, números y símbolos ASCII sin espacios.',
      long: 'El límite es de 511 caracteres.', short: 'Pega la clave completa.',
      sending: 'Enviando…', unit: ' caracteres',
      confirm: 'Confirma en el dispositivo',
      compare: 'Guarda la clave solo si los cuatro últimos caracteres y la longitud coinciden con los que muestra el dispositivo.',
      check: 'Revisa la pantalla del dispositivo',
      retry: 'Si no ves una solicitud de confirmación, escanea un nuevo código QR e inténtalo de nuevo.',
      expired: 'Se agotó el tiempo', rescan: 'Abre un nuevo código QR en el dispositivo y escanéalo.',
      offline: 'No se pudo conectar al dispositivo', reconnect: 'Conéctate a la misma red Wi-Fi y escanea un nuevo código QR en el dispositivo.'
    }
  }[language];
  document.documentElement.lang = language === 'zh' ? 'zh-Hans' : language;
  document.title = text.title + ' · OpenAI Live';
  el('title').textContent = text.checking;
  timer.setAttribute('aria-label', text.time);
  for (const id of ['fingerprint', 'fallback', 'keyLabel', 'send', 'privacy']) {
    el(id).textContent = text[id];
  }
  key.placeholder = text.placeholder;
  el('footer').hidden = false;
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
    finish(text.expired, text.rescan);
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
    el('notice').textContent = invalid ? text.invalid :
      n > 511 ? text.long : n > 0 && n < 16 ? text.short : '';
    send.disabled = key.disabled || invalid || n < 16 || n > 511;
  }

  async function submit() {
    if (sending || !token || send.disabled) return;
    if (Date.now() >= deadline) return expired();
    sending = true;
    clearInterval(interval);
    send.textContent = text.sending;
    key.disabled = check.disabled = send.disabled = true;
    const receipt = '•••• ' + key.value.slice(-4) + ' · ' + key.value.length + text.unit;
    try {
      const transfer = post('/key', token + key.value);
      key.value = token = '';
      await transfer;
      finish(text.confirm, text.compare, receipt);
    } catch {
      finish(text.check, text.retry);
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
      el('title').textContent = text.title;
      el('message').textContent = text.message;
      check.checked = false;
      timer.hidden = el('details').hidden = false;
      update();
      interval = setInterval(tick, 1000);
      tick();
    } catch {
      finish(text.offline, text.reconnect);
    }
  }
  open();
})();
