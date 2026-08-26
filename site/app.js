const body = document.body;

const translations = {
  zh: {
    "meta.title": "MIST | 临时安全通信门户",
    "nav.download": "下载",
    "nav.docs": "文档",
    "nav.security": "安全",
    "nav.join": "加入我们",
    "nav.webSend": "网页发送",
    "home.pill": "临时安全通信",
    "home.tagline": "发送一次。清理一次。",
    "home.lede": "MIST 把临时身份、端侧加密和一次性网页发送放在同一条边界清楚的通信路径里。",
    "home.ctaSend": "Web Send",
    "home.ctaDownload": "下载客户端",
    "home.cardDesktopTitle": "MIST Desktop",
    "home.cardDesktopCopy": "完整通信入口。Live ID、端侧加密、发送、接收和清理动作在客户端完成。",
    "home.cardDesktopAction": "下载",
    "home.cardWebTitle": "一次输入。一次载荷。",
    "home.cardWebCopy": "网页入口用于一次轻量发送：500 字文本，或一个 1 MB 以内的白名单文件。",
    "home.cardWebAction": "打开 Web Send",
    "home.cardRelayCopy": "当前公网中继部署在 Kansas City。公网映射保持在门户外部。",
    "home.cardBoundaryTitle": "小入口。",
    "home.cardBoundaryCopy": "门户只承载发布、下载、文档和网页发送。通信体验回到客户端。",
    "home.cardBoundaryAction": "安全简报",
    "home.tileClient": "桌面端",
    "home.tileClientAction": "下载",
    "home.tileSend": "网页发送",
    "home.tileSendAction": "打开",
    "home.tileRelay": "公网中继",
    "home.tileBoundary": "网页边界",
    "home.tileBoundaryAction": "安全",
    "home.ruleOne": "动作",
    "home.ruleOneValue": "发送",
    "home.ruleTwo": "容量",
    "home.ruleTwoValue": "500 字 / 1 MB",
    "home.ruleThree": "完成",
    "home.ruleThreeValue": "清理状态",
    "home.ledgerOneTitle": "短时身份",
    "home.ledgerOneCopy": "每次连接使用当下 Live ID。时间窗口结束后更新，下一次重新建立。",
    "home.ledgerTwoTitle": "密文信封",
    "home.ledgerTwoCopy": "Relay 承担路由，把加密后的信封送到接收端。明文处理留在端侧。",
    "home.ledgerThreeTitle": "网页发送",
    "home.ledgerThreeCopy": "文本最多 500 字，文件最多 1 MB。提交后回到干净入口。",
    "home.statusTitle": "MIST 为网页保留一个动作：发送，然后清理。",
    "home.statusCopy": "完整通信在客户端。门户提供发布信息、下载、文档和一次性网页发送入口。",
    "home.relayCopy": "当前公网中继位于美国密苏里州堪萨斯城。地图把部署点放进画面，端口映射展示实际访问入口。",
    "home.downloadTitle": "客户端入口已就位。",
    "home.downloadAction": "进入下载中心",
    "mock.current": "当前连接",
    "mock.activity": "动态",
    "mock.settings": "设置",
    "mock.identityOnline": "身份在线",
    "mock.online": "Encrypted / Online",
    "mock.liveId": "你的 Live ID",
    "mock.connectTitle": "连接另一台设备",
    "mock.connectCopy": "输入对方当前 Live ID，或使用线下收到的一次性密钥。",
    "mock.key": "一次性密钥",
    "mock.input": "输入 MIST Live ID",
    "mock.connect": "连接",
    "mock.keep": "阅后即焚",
    "mock.default": "默认开启",
    "mock.ready": "等待连接",
    "mock.protocolCopy": "Relay 传递密文信封。一次性发送完成后进入清理状态。",
    "page.download.title": "下载 | MIST",
    "page.download.eyebrow": "DOWNLOAD",
    "page.download.h1": "选择你的 MIST 入口。",
    "page.download.copy": "桌面端是完整体验。移动端与 Linux 入口为正式发布预留，校验信息会随发布包补齐。",
    "page.download.windowsCopy": "暗黑版优先的桌面客户端，包含 Live ID、一次性密钥、端侧加密与发送接收流程。",
    "page.download.mobileCopy": "移动端安装包入口，正式发布后补充签名与版本说明。",
    "page.download.linuxCopy": "Debian/Ubuntu 发行包入口，适合桌面和受控环境。",
    "page.download.release": "前往 Release",
    "page.docs.title": "文档 | MIST",
    "page.docs.eyebrow": "DOCS",
    "page.docs.h1": "先定义入口，再定义动作。",
    "page.docs.copy": "MIST 把桌面端、网页端和中继层拆开处理。每个入口都有清楚的容量、时间和状态边界。",
    "page.docs.strictTitle": "严格模式",
    "page.docs.strictCopy": "发送方输入接收方当前 Live ID。浏览器只在内存中生成本次发送材料，请求携带时间戳、载荷摘要和 Ed25519 签名。",
    "page.docs.strictOne": "适合高敏感场景",
    "page.docs.strictTwo": "依赖接收方当前 Live ID",
    "page.docs.strictThree": "协商超时后回到初始状态",
    "page.docs.easyTitle": "便利模式",
    "page.docs.easyCopy": "接收端临时启用一次性密钥映射。网页发送方输入密钥后，服务端用它发现当前 Live ID，映射命中后立即删除。",
    "page.docs.easyOne": "接收端显式开启",
    "page.docs.easyTwo": "TTL 全局上限 5 分钟",
    "page.docs.easyThree": "密钥强度取决于输入随机性",
    "page.security.title": "安全 | MIST",
    "page.security.eyebrow": "SECURITY",
    "page.security.h1": "威胁模型先于功能边界。",
    "page.security.copy": "门户、网页发送和中继服务都围绕同一原则：少暴露、短存在、可清理。",
    "page.security.oneTitle": "服务端妥协",
    "page.security.oneCopy": "最高优先级风险。中继层只允许短暂路由材料存在于内存，消息内容、密钥和长期身份留在端侧。",
    "page.security.twoTitle": "网页注入",
    "page.security.twoCopy": "/web-send 使用 no-store 响应头和一次性内存状态，发送完成后进入终止页面。",
    "page.security.threeTitle": "便利密钥",
    "page.security.threeCopy": "一次性密钥用于发现当前 Live ID。命中后删除映射，失败时返回通用错误，降低枚举信号。",
    "page.faq.title": "FAQ | MIST",
    "page.faq.eyebrow": "FAQ",
    "page.faq.h1": "边界写在问题前面。",
    "page.faq.q1": "网页端可以做什么？",
    "page.faq.a1": "网页端用于发送少量内容。接收、历史、身份更新和完整通信体验放在客户端。",
    "page.faq.q2": "便利模式安全吗？",
    "page.faq.a2": "便利模式由接收端显式开启。它适合低摩擦场景，强度取决于一次性密钥的随机性。",
    "page.faq.q3": "服务端会看到内容吗？",
    "page.faq.a3": "中继处理密文信封。正式服务端按端到端加密路径运行，明文内容由端侧处理。",
    "page.faq.q4": "为什么限制 500 字和 1 MB 文件？",
    "page.faq.a4": "网页入口适合轻量传递。容量限制让它保持明确、短暂、易清理。",
    "page.join.title": "加入我们 | MIST",
    "page.join.eyebrow": "JOIN",
    "page.join.h1": "加入 MIST 团队。",
    "page.join.copy": "我们寻找能在客户端体验、协议实现、平台支持与产品协作上长期配合的人。",
    "page.join.panelTitle": "联系方式",
    "page.join.panelCopy": "请通过联系我们连接的那个群组与我们联系。",
    "page.join.contactLink": "联系我们连接的那个群组",
    "page.join.focusTitle": "我们更关注",
    "page.join.focusOne": "交付质量和代码可维护性",
    "page.join.focusTwo": "清晰沟通和稳定协作",
    "page.join.focusThree": "对边界、隐私和正式发布节奏的理解",
    "footer.back": "返回首页",
    "footer.line": "MIST 为临时安全通信保留一条克制的网页入口。"
  },
  en: {
    "meta.title": "MIST | Temporary Secure Communication",
    "nav.download": "Download",
    "nav.docs": "Docs",
    "nav.security": "Security",
    "nav.join": "Join",
    "nav.webSend": "Web Send",
    "home.pill": "Temporary secure contact",
    "home.tagline": "Send once. Clear after.",
    "home.lede": "MIST puts short-lived identity, endpoint encryption, and one-shot web sending on a communication path with clear boundaries.",
    "home.ctaSend": "Web Send",
    "home.ctaDownload": "Download Client",
    "home.cardDesktopTitle": "MIST Desktop",
    "home.cardDesktopCopy": "The full communication entry. Live ID, endpoint encryption, send, receive, and cleanup happen in the client.",
    "home.cardDesktopAction": "Download",
    "home.cardWebTitle": "One input. One payload.",
    "home.cardWebCopy": "The web entry sends one light payload: 500 characters, or one whitelisted file under 1 MB.",
    "home.cardWebAction": "Open Web Send",
    "home.cardRelayCopy": "The current public relay is deployed in Kansas City. Public mapping stays outside the portal.",
    "home.cardBoundaryTitle": "Small surface.",
    "home.cardBoundaryCopy": "The portal carries release notes, downloads, docs, and Web Send. Communication returns to the client.",
    "home.cardBoundaryAction": "Security brief",
    "home.tileClient": "Desktop client",
    "home.tileClientAction": "Download",
    "home.tileSend": "Web Send",
    "home.tileSendAction": "Open",
    "home.tileRelay": "Public relay",
    "home.tileBoundary": "Web boundary",
    "home.tileBoundaryAction": "Security",
    "home.ruleOne": "Action",
    "home.ruleOneValue": "Send",
    "home.ruleTwo": "Capacity",
    "home.ruleTwoValue": "500 chars / 1 MB",
    "home.ruleThree": "Finish",
    "home.ruleThreeValue": "Clean state",
    "home.ledgerOneTitle": "Short-lived identity",
    "home.ledgerOneCopy": "Each connection uses the current Live ID. When the time window ends, it rotates and the next contact starts fresh.",
    "home.ledgerTwoTitle": "Ciphertext envelopes",
    "home.ledgerTwoCopy": "Relay handles routing and delivers encrypted envelopes to the receiver. Plaintext work stays on the endpoints.",
    "home.ledgerThreeTitle": "Web Send",
    "home.ledgerThreeCopy": "Text is capped at 500 characters and files at 1 MB. After submit, the page returns to a clean entry.",
    "home.statusTitle": "MIST keeps one web motion: send and clear.",
    "home.statusCopy": "The full communication experience lives in the client. The portal carries release notes, downloads, docs, and one-shot Web Send.",
    "home.relayCopy": "The current public relay is in Kansas City, Missouri. The map places the deployment point in context, and the port map shows the public entry.",
    "home.downloadTitle": "Client entry is ready.",
    "home.downloadAction": "Go to Download Center",
    "mock.current": "Current connection",
    "mock.activity": "Activity",
    "mock.settings": "Settings",
    "mock.identityOnline": "Identity online",
    "mock.online": "Encrypted / Online",
    "mock.liveId": "Your Live ID",
    "mock.connectTitle": "Connect another device",
    "mock.connectCopy": "Enter the receiver's current Live ID, or use a one-time key received out of band.",
    "mock.key": "One-time key",
    "mock.input": "Enter MIST Live ID",
    "mock.connect": "Connect",
    "mock.keep": "Burn after read",
    "mock.default": "On by default",
    "mock.ready": "Ready for connection",
    "mock.protocolCopy": "Relay delivers ciphertext envelopes. A one-shot send enters cleanup after completion.",
    "page.download.title": "Download | MIST",
    "page.download.eyebrow": "DOWNLOAD",
    "page.download.h1": "Choose your MIST entry.",
    "page.download.copy": "The desktop client is the full experience. Mobile and Linux entries are reserved for the formal release, with checksums added alongside packages.",
    "page.download.windowsCopy": "A dark-first desktop client with Live ID, one-time keys, endpoint encryption, and send/receive flows.",
    "page.download.mobileCopy": "Mobile package entry. Signatures and version notes will be added with the formal release.",
    "page.download.linuxCopy": "Debian/Ubuntu package entry for desktop and controlled environments.",
    "page.download.release": "Go to Release",
    "page.docs.title": "Docs | MIST",
    "page.docs.eyebrow": "DOCS",
    "page.docs.h1": "Define the entry, then the action.",
    "page.docs.copy": "MIST separates the desktop client, web entry, and relay layer. Each entry has clear capacity, time, and state boundaries.",
    "page.docs.strictTitle": "Strict mode",
    "page.docs.strictCopy": "The sender enters the receiver's current Live ID. The browser creates send material in memory and attaches timestamp, payload digest, and Ed25519 signature.",
    "page.docs.strictOne": "For sensitive scenarios",
    "page.docs.strictTwo": "Uses the receiver's current Live ID",
    "page.docs.strictThree": "Returns to initial state after timeout",
    "page.docs.easyTitle": "Convenience mode",
    "page.docs.easyCopy": "The receiver temporarily enables a one-time key mapping. The web sender enters the key; the server uses it to find the current Live ID and deletes the mapping after a hit.",
    "page.docs.easyOne": "Receiver-enabled",
    "page.docs.easyTwo": "Global TTL capped at 5 minutes",
    "page.docs.easyThree": "Key strength depends on input randomness",
    "page.security.title": "Security | MIST",
    "page.security.eyebrow": "SECURITY",
    "page.security.h1": "Threat model before feature boundary.",
    "page.security.copy": "The portal, Web Send, and relay service follow the same principle: minimal exposure, short lifetime, clear cleanup.",
    "page.security.oneTitle": "Server compromise",
    "page.security.oneCopy": "The highest-priority risk. The relay layer keeps short routing material in memory while message content, keys, and long-lived identity stay on endpoints.",
    "page.security.twoTitle": "Web injection",
    "page.security.twoCopy": "/web-send uses no-store headers and one-shot memory state, then moves to a terminal page after sending.",
    "page.security.threeTitle": "Convenience key",
    "page.security.threeCopy": "A one-time key discovers the current Live ID. Mapping is deleted after a hit; failures return a generic error to reduce enumeration signals.",
    "page.faq.title": "FAQ | MIST",
    "page.faq.eyebrow": "FAQ",
    "page.faq.h1": "The boundary comes before the question.",
    "page.faq.q1": "What can the web entry do?",
    "page.faq.a1": "It sends a small payload. Receive, history, identity rotation, and the full communication experience live in the client.",
    "page.faq.q2": "Is convenience mode secure?",
    "page.faq.a2": "Convenience mode is enabled by the receiver. It fits lower-friction moments, and its strength depends on one-time key randomness.",
    "page.faq.q3": "Can the server see content?",
    "page.faq.a3": "Relay handles ciphertext envelopes. The production path follows endpoint encryption, with plaintext handled on the endpoints.",
    "page.faq.q4": "Why cap text at 500 chars and files at 1 MB?",
    "page.faq.a4": "The web entry is for lightweight transfer. The caps keep it explicit, temporary, and easy to clear.",
    "page.join.title": "Join Us | MIST",
    "page.join.eyebrow": "JOIN",
    "page.join.h1": "Join the MIST team.",
    "page.join.copy": "We are looking for people who can work long-term across client experience, protocol implementation, platform support, and product collaboration.",
    "page.join.panelTitle": "Contact",
    "page.join.panelCopy": "Please reach us through the group linked from Contact Us.",
    "page.join.contactLink": "Contact Us linked group",
    "page.join.focusTitle": "What we value",
    "page.join.focusOne": "Delivery quality and maintainable code",
    "page.join.focusTwo": "Clear communication and stable collaboration",
    "page.join.focusThree": "Understanding of boundaries, privacy, and formal release pacing",
    "footer.back": "Back Home",
    "footer.line": "MIST keeps a restrained web entry for temporary secure contact."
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
    // Static pages still work when storage is unavailable.
  }
};

const storedTheme = getStoredValue("mist-theme");

if (storedTheme === "light") {
  body.classList.remove("theme-dark");
  body.classList.add("theme-light");
}

function applyLanguage(lang) {
  const dictionary = translations[lang] || translations.zh;
  document.documentElement.lang = lang === "en" ? "en" : "zh-CN";

  document.querySelectorAll("[data-i18n]").forEach((node) => {
    const value = dictionary[node.dataset.i18n];
    if (value) node.textContent = value;
  });

  document.querySelectorAll("[data-i18n-title]").forEach((node) => {
    const value = dictionary[node.dataset.i18nTitle];
    if (value) node.setAttribute("title", value);
  });

  document.querySelector("[data-lang-label]")?.replaceChildren(document.createTextNode(lang === "en" ? "中文" : "EN"));

  const titleKey = document.querySelector("title")?.dataset.i18n;
  if (titleKey && dictionary[titleKey]) document.title = dictionary[titleKey];

  setStoredValue("mist-lang", lang);
}

let activeLanguage = getStoredValue("mist-lang") === "en" ? "en" : "zh";
applyLanguage(activeLanguage);

document.querySelector("[data-theme-toggle]")?.addEventListener("click", () => {
  const light = body.classList.toggle("theme-light");
  body.classList.toggle("theme-dark", !light);
  setStoredValue("mist-theme", light ? "light" : "dark");
});

document.querySelector("[data-lang-toggle]")?.addEventListener("click", () => {
  activeLanguage = activeLanguage === "en" ? "zh" : "en";
  applyLanguage(activeLanguage);
});

const header = document.querySelector("[data-elevate]");
const syncHeader = () => header?.classList.toggle("is-elevated", window.scrollY > 8);
syncHeader();
window.addEventListener("scroll", syncHeader, { passive: true });

const observer = new IntersectionObserver((entries) => {
  for (const entry of entries) {
    if (entry.isIntersecting) {
      entry.target.classList.add("is-visible");
      observer.unobserve(entry.target);
    }
  }
}, { threshold: 0.16 });

document.querySelectorAll(".reveal").forEach((node) => observer.observe(node));

const ids = [
  "MIST-OW4F-264470",
  "MIST-H7Q2-109384",
  "MIST-KC9A-552018",
  "MIST-X255-830721"
];
let idIndex = 0;
window.setInterval(() => {
  idIndex = (idIndex + 1) % ids.length;
  document.querySelectorAll("[data-rotating-id], [data-rotating-id-copy]").forEach((node) => {
    node.textContent = ids[idIndex];
  });
}, 5600);

const demoPlayer = document.querySelector("[data-demo-player]");
document.querySelector("[data-play-demo]")?.addEventListener("click", () => {
  demoPlayer?.classList.remove("is-playing");
  window.requestAnimationFrame(() => {
    demoPlayer?.classList.add("is-playing");
  });
});
