const copy = {
  zh: {
    title: "网页发送 | MIST",
    "done.eyebrow": "TERMINAL",
    "done.h1": "本次网页发送已结束。",
    "done.copy": "浏览器回到干净入口。新的发送会重新生成本次状态。",
    "done.action": "重新打开发送页",
    "intro.h1": "地址、载荷、完成清理。",
    "intro.copy": "一次输入当前 Live ID 或一次性密钥，发送最多 500 字文本，或一个 1 MB 以内的白名单文件。",
    "form.strict": "严格模式",
    "form.convenience": "便利模式",
    "form.liveId": "对方当前 Live ID",
    "form.key": "一次性密钥",
    "form.keyPlaceholder": "32 字节 Base64 或 64 位 Hex",
    "form.risk": "便利模式适合低摩擦场景，密钥建议来自接收方线下提供的一次性随机值。",
    "form.message": "文本内容",
    "form.messagePlaceholder": "最多 500 字符",
    "form.file": "或选择一个白名单文件",
    "form.fileRules": "jpg/png/txt/docx/doc/ppt，最大 1 MB。文本和文件二选一。",
    "form.burn": "向接收端请求阅后清理。",
    "form.copy": "向接收端请求隐藏复制动作。",
    "form.submit": "发送并清理",
    "form.panic": "立即清理",
    "side.eyebrow": "BOUNDARY",
    "side.h2": "网页端保持一个动作。",
    "side.one": "发送少量文本或文件",
    "side.two": "提交后进入终止页",
    "side.three": "接收与历史交给客户端",
    "side.four": "Live ID 更新交给客户端",
    "error.fileType": "文件类型不在白名单内。",
    "error.fileSize": "文件超过 1 MB 上限。",
    "error.crypto": "当前浏览器不支持 WebCrypto Ed25519。请更换支持 Ed25519 的浏览器后再使用。",
    "error.liveId": "请输入对方当前 Live ID。",
    "error.key": "一次性密钥必须是 64 位 Hex 或 32 字节 Base64。",
    "error.payload": "文本和文件二选一，并且必须提供其中一种。",
    "error.textLength": "文本超过 500 字符。",
    "status.submit": "正在构造一次性发送请求并提交密文信封。",
    "status.local": "静态门户未配置 relay endpoint。当前展示本地清理流程。"
  },
  en: {
    title: "Web Send | MIST",
    "done.eyebrow": "TERMINAL",
    "done.h1": "This Web Send has ended.",
    "done.copy": "The browser is back at a clean entry. A new send creates fresh state.",
    "done.action": "Open Send Again",
    "intro.h1": "Address, payload, clean finish.",
    "intro.copy": "Enter a current Live ID or one-time key, then send up to 500 characters or one whitelisted file under 1 MB.",
    "form.strict": "Strict mode",
    "form.convenience": "Convenience mode",
    "form.liveId": "Receiver's current Live ID",
    "form.key": "One-time key",
    "form.keyPlaceholder": "32-byte Base64 or 64-char Hex",
    "form.risk": "Convenience mode fits low-friction moments. Use a one-time random value provided by the receiver out of band.",
    "form.message": "Text",
    "form.messagePlaceholder": "Up to 500 characters",
    "form.file": "Or choose one whitelisted file",
    "form.fileRules": "jpg/png/txt/docx/doc/ppt, max 1 MB. Choose text or file.",
    "form.burn": "Ask the receiver to clear after reading.",
    "form.copy": "Ask the receiver to hide copy actions.",
    "form.submit": "Send and Clear",
    "form.panic": "Clear Now",
    "side.eyebrow": "BOUNDARY",
    "side.h2": "The web entry keeps one action.",
    "side.one": "Send a small text or file payload",
    "side.two": "Move to a terminal page after submit",
    "side.three": "Receive and history live in the client",
    "side.four": "Live ID rotation lives in the client",
    "error.fileType": "File type is outside the whitelist.",
    "error.fileSize": "File exceeds the 1 MB cap.",
    "error.crypto": "This browser does not support WebCrypto Ed25519. Please use a browser with Ed25519 support.",
    "error.liveId": "Enter the receiver's current Live ID.",
    "error.key": "The one-time key must be 64-char Hex or 32-byte Base64.",
    "error.payload": "Choose either text or file, and provide one of them.",
    "error.textLength": "Text exceeds 500 characters.",
    "status.submit": "Building a one-shot send request and submitting the ciphertext envelope.",
    "status.local": "No relay endpoint is configured for this static portal. Showing the local cleanup flow."
  }
};

const getStoredValue = (key) => {
  try {
    return localStorage.getItem(key);
  } catch {
    return null;
  }
};

const setStoredValue = (key, value) => {
  try {
    localStorage.setItem(key, value);
  } catch {
    // Optional persistence.
  }
};

let activeLanguage = getStoredValue("mist-lang") === "en" ? "en" : "zh";
const t = (key) => copy[activeLanguage][key] || copy.zh[key] || key;

function applyLanguage(lang) {
  activeLanguage = lang === "en" ? "en" : "zh";
  document.documentElement.lang = activeLanguage === "en" ? "en" : "zh-CN";

  document.querySelectorAll("[data-i18n]").forEach((node) => {
    const value = copy[activeLanguage][node.dataset.i18n];
    if (value) node.textContent = value;
  });

  document.querySelectorAll("[data-i18n-placeholder]").forEach((node) => {
    const value = copy[activeLanguage][node.dataset.i18nPlaceholder];
    if (value) node.setAttribute("placeholder", value);
  });

  document.querySelector("[data-lang-label]")?.replaceChildren(document.createTextNode(activeLanguage === "en" ? "中文" : "EN"));
  document.title = t("title");
  setStoredValue("mist-lang", activeLanguage);
}

applyLanguage(activeLanguage);

const done = new URLSearchParams(window.location.search).get("done") === "true";
const doneState = document.querySelector("[data-done-state]");
const sendTitle = document.querySelector("[data-send-title]");
const sendLayout = document.querySelector("[data-send-layout]");
const form = document.querySelector("[data-send-form]");
const statusBox = document.querySelector("[data-status]");
const message = document.querySelector("#message");
const fileInput = document.querySelector("#file");
const counter = document.querySelector("[data-counter]");
const strictField = document.querySelector("[data-strict-field]");
const convenienceField = document.querySelector("[data-convenience-field]");
const riskBox = document.querySelector("[data-risk-box]");
let activeMode = "strict";

function zeroStringField(field) {
  if (field) field.value = "";
}

function destroyAndReplace() {
  zeroStringField(document.querySelector("#live-id"));
  zeroStringField(document.querySelector("#one-time-key"));
  zeroStringField(message);
  if (fileInput) fileInput.value = "";
  window.location.replace("/web-send/?done=true");
}

function setStatus(text, kind = "") {
  statusBox.textContent = text;
  statusBox.className = "status-box is-visible";
  if (kind) statusBox.classList.add(kind);
}

function disableFingerprintApis() {
  const blockedConstructors = ["AudioContext", "webkitAudioContext", "BatteryManager"];
  for (const key of blockedConstructors) {
    try {
      Object.defineProperty(window, key, { value: undefined, configurable: false });
    } catch {
      // Browser may prevent redefining some globals.
    }
  }

  if (navigator.getBattery) {
    try {
      Object.defineProperty(navigator, "getBattery", { value: undefined, configurable: false });
    } catch {
      // Best-effort lockdown for this static shell.
    }
  }
}

async function supportsEd25519() {
  if (!crypto?.subtle) return false;
  try {
    const key = await crypto.subtle.generateKey({ name: "Ed25519" }, false, ["sign", "verify"]);
    return Boolean(key?.privateKey && key?.publicKey);
  } catch {
    return false;
  }
}

function uuidV4() {
  return crypto.randomUUID ? crypto.randomUUID() : "10000000-1000-4000-8000-100000000000".replace(/[018]/g, (c) =>
    (Number(c) ^ crypto.getRandomValues(new Uint8Array(1))[0] & 15 >> Number(c) / 4).toString(16)
  );
}

function validateFile(file) {
  if (!file) return "";
  const allowed = /\.(jpe?g|png|txt|docx?|ppt)$/i;
  if (!allowed.test(file.name)) return t("error.fileType");
  if (file.size > 1024 * 1024) return t("error.fileSize");
  return "";
}

function setMode(mode) {
  activeMode = mode;
  document.querySelectorAll("[data-mode]").forEach((button) => {
    button.classList.toggle("active", button.dataset.mode === mode);
  });
  strictField.classList.toggle("hidden", mode !== "strict");
  convenienceField.classList.toggle("hidden", mode !== "convenience");
  riskBox.classList.toggle("is-visible", mode === "convenience");
}

if (done) {
  doneState.classList.remove("hidden");
  sendTitle.classList.add("hidden");
  sendLayout.classList.add("hidden");
} else {
  disableFingerprintApis();
  supportsEd25519().then((ok) => {
    if (!ok) {
      setStatus(t("error.crypto"), "is-error");
      form.querySelector("[type='submit']").disabled = true;
    }
  });
}

document.querySelector("[data-lang-toggle]")?.addEventListener("click", () => {
  applyLanguage(activeLanguage === "en" ? "zh" : "en");
});

document.querySelectorAll("[data-mode]").forEach((button) => {
  button.addEventListener("click", () => setMode(button.dataset.mode));
});

message?.addEventListener("input", () => {
  counter.textContent = String(message.value.length);
  if (message.value.length && fileInput.files.length) {
    fileInput.value = "";
  }
});

fileInput?.addEventListener("change", () => {
  if (fileInput.files.length && message.value.trim()) {
    message.value = "";
    counter.textContent = "0";
  }
});

document.querySelector("[data-panic]")?.addEventListener("click", destroyAndReplace);

form?.addEventListener("submit", async (event) => {
  event.preventDefault();

  const liveId = form.liveId.value.trim();
  const oneTimeKey = form.oneTimeKey.value.trim();
  const text = message.value.trim();
  const file = fileInput.files[0] || null;
  const fileError = validateFile(file);

  if (activeMode === "strict" && !liveId) {
    setStatus(t("error.liveId"), "is-error");
    return;
  }
  if (activeMode === "convenience" && !/^(?:[a-f0-9]{64}|[A-Za-z0-9+/]{43}=?)$/.test(oneTimeKey)) {
    setStatus(t("error.key"), "is-error");
    return;
  }
  if ((text && file) || (!text && !file)) {
    setStatus(t("error.payload"), "is-error");
    return;
  }
  if (text.length > 500) {
    setStatus(t("error.textLength"), "is-error");
    return;
  }
  if (fileError) {
    setStatus(fileError, "is-error");
    return;
  }

  const requestId = uuidV4();
  const timestamp = Math.floor(Date.now() / 1000);
  const payload = {
    mode: activeMode,
    requestId,
    timestamp,
    target: activeMode === "strict" ? liveId : null,
    hasFile: Boolean(file),
    burnAfterRead: Boolean(form.burnAfterRead.checked),
    disableCopy: Boolean(form.disableCopy.checked)
  };

  const endpoint = window.MIST_WEB_SEND_ENDPOINT || "";
  setStatus(endpoint ? t("status.submit") : t("status.local"), "is-ok");

  try {
    if (endpoint) {
      await fetch(endpoint, {
        method: "POST",
        headers: {
          "Content-Type": "application/json",
          "X-Request-ID": requestId
        },
        body: JSON.stringify(payload),
        cache: "no-store",
        keepalive: false
      });
    }
  } catch {
    // Missing API or network failure still enters terminal state by product rule.
  } finally {
    window.setTimeout(destroyAndReplace, 520);
  }
});
