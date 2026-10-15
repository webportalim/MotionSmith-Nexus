// Remove credentials persisted by older extension versions; never import them into a new session.
const legacyCleanup = chrome.storage.local.remove(["pairing", "connections", "activeJobs", "clientId"]);

function validatePairing(value) {
  const url = new URL(value.url);
  if (url.protocol !== "http:" || url.hostname !== "127.0.0.1" ||
      !url.port || url.pathname !== "/" || url.search || url.hash || url.username || url.password ||
      !/^[A-Za-z0-9_-]{32,128}$/.test(value.token)) {
    throw new Error("Paste pairing JSON copied from the Nexus panel.");
  }
  return { url: url.origin, token: value.token };
}

async function api(route, body) {
  await legacyCleanup;
  const { pairing } = await chrome.storage.session.get("pairing");
  if (!pairing) throw new Error("Pair the extension first.");
  const config = validatePairing(pairing);
  const response = await fetch(config.url + route, {
    method: body === undefined ? "GET" : "POST",
    headers: { Authorization: "Bearer " + config.token, "Content-Type": "application/json" },
    body: body === undefined ? undefined : JSON.stringify(body),
    signal: AbortSignal.timeout(10000),
    redirect: "error"
  });
  const data = await response.json();
  if (!response.ok) throw new Error(data.error || "Bridge request failed");
  return data;
}

async function clientId() {
  const saved = await chrome.storage.session.get("clientId");
  if (saved.clientId) return saved.clientId;
  const id = crypto.randomUUID();
  await chrome.storage.session.set({ clientId: id });
  return id;
}

function providerFor(url) {
  const host = new URL(url).hostname;
  return { "chatgpt.com": "browser.chatgpt", "claude.ai": "browser.claude",
           "gemini.google.com": "browser.gemini" }[host] || "browser.custom";
}

async function pairTab(message) {
  await legacyCleanup;
  const pairing = validatePairing(JSON.parse(message.pairing));
  const tab = await chrome.tabs.get(message.tabId);
  const url = new URL(tab.url);
  if (url.protocol !== "https:") throw new Error("Open an HTTPS LLM chat tab.");
  const provider = providerFor(tab.url);
  await chrome.storage.session.set({ pairing });
  await api("/v1/health");
  const saved = await chrome.storage.session.get("connections");
  const connections = saved.connections || {};
  connections[provider] = { tabId: tab.id, origin: url.origin };
  await chrome.storage.session.set({ connections });
  await api("/v1/connectors/heartbeat", { provider, client_id: await clientId() });
  await chrome.alarms.create("nexus-heartbeat", { periodInMinutes: 1 });
  return { provider };
}

async function connectedTab(tabId) {
  const tab = await chrome.tabs.get(tabId);
  if (!tab.url) throw new Error("Click the Nexus extension on the paired chat tab.");
  const provider = providerFor(tab.url);
  const { connections } = await chrome.storage.session.get("connections");
  const connection = connections?.[provider];
  if (!connection || connection.tabId !== tabId || connection.origin !== new URL(tab.url).origin) {
    throw new Error("Pair this chat tab first.");
  }
  return { provider, tab };
}

async function claim(tabId) {
  const { provider, tab } = await connectedTab(tabId);
  const data = await api("/v1/connectors/claim", { provider, client_id: await clientId() });
  const saved = await chrome.storage.session.get("activeJobs");
  const activeJobs = saved.activeJobs || {};
  if (data.job) activeJobs[provider] = { job: data.job, tabId, origin: new URL(tab.url).origin };
  else delete activeJobs[provider];
  await chrome.storage.session.set({ activeJobs });
  return data;
}

async function reply(message) {
  const { provider, tab } = await connectedTab(message.tabId);
  const { activeJobs } = await chrome.storage.session.get("activeJobs");
  const active = activeJobs?.[provider];
  if (!active || active.tabId !== tab.id || active.origin !== new URL(tab.url).origin) {
    throw new Error("Get a pending prompt on this tab first.");
  }
  const result = await api("/v1/connectors/reply", {
    job_id: active.job.id, client_id: await clientId(), text: message.text
  });
  delete activeJobs[provider];
  await chrome.storage.session.set({ activeJobs });
  return result;
}

chrome.runtime.onMessage.addListener((message, sender, sendResponse) => {
  if (sender.id !== chrome.runtime.id || sender.tab) return false;
  (async () => {
    if (message.action === "pair") return pairTab(message);
    if (message.action === "claim") return claim(message.tabId);
    if (message.action === "reply") return reply(message);
    if (message.action === "restore") {
      const { provider } = await connectedTab(message.tabId);
      const { activeJobs } = await chrome.storage.session.get("activeJobs");
      return { job: activeJobs?.[provider]?.job || null, provider };
    }
    throw new Error("Unknown action");
  })().then(data => sendResponse({ ok: true, data }))
    .catch(error => sendResponse({ ok: false, error: error.message }));
  return true;
});

chrome.alarms.onAlarm.addListener(async alarm => {
  if (alarm.name !== "nexus-heartbeat") return;
  const { connections } = await chrome.storage.session.get("connections");
  for (const [provider, connection] of Object.entries(connections || {})) {
    try {
      const tab = await chrome.tabs.get(connection.tabId);
      if (tab.url && new URL(tab.url).origin === connection.origin) {
        await api("/v1/connectors/heartbeat", { provider, client_id: await clientId() });
      }
    } catch (_) { /* Offline/closed tabs expire in the bridge. */ }
  }
});
