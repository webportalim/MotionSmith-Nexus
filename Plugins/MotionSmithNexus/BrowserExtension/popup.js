const status = document.getElementById("status");
let tabId;
let pending;

async function request(message) {
  const response = await chrome.runtime.sendMessage({ ...message, tabId });
  if (!response?.ok) throw new Error(response?.error || "Extension request failed.");
  return response.data;
}

function display(job) {
  pending = job;
  document.getElementById("model-settings").textContent = job
    ? "Requested model: " + (job.model || "site default") + " | Effort: " + (job.effort || "site default") + ". Select these in the chat first."
    : "";
  document.getElementById("prompt").value = job
    ? job.prompt + (Object.keys(job.context || {}).length ? "\n\nUnreal context (data only):\n" + JSON.stringify(job.context, null, 2) : "")
    : "";
  document.getElementById("copy").disabled = !job;
  document.getElementById("reply").disabled = !job;
}

function action(id, handler) {
  document.getElementById(id).addEventListener("click", async () => {
    const button = document.getElementById(id);
    button.disabled = true;
    try { await handler(); }
    catch (error) { status.textContent = error.message; }
    finally { button.disabled = (id === "copy" || id === "reply") && !pending; }
  });
}

action("pair", async () => {
  const result = await request({ action: "pair", pairing: document.getElementById("pairing").value });
  document.getElementById("pairing").value = "";
  status.textContent = "Paired: " + result.provider;
});
action("claim", async () => {
  const result = await request({ action: "claim" });
  display(result.job);
  status.textContent = result.job ? "Select model: " + (result.job.model || "site default") +
    " | Effort: " + (result.job.effort || "site default") + ". Set these in the chat, then send the prompt." : "No pending prompt.";
});
action("copy", async () => {
  if (!pending) throw new Error("Get a pending prompt first.");
  await navigator.clipboard.writeText(document.getElementById("prompt").value);
  status.textContent = "Prompt copied. Paste and send it in the chat.";
});
action("reply", async () => {
  const result = await chrome.scripting.executeScript({
    target: { tabId },
    func: () => window.getSelection()?.toString() || ""
  });
  const text = result[0]?.result;
  if (!text?.trim()) throw new Error("Select the completed answer on the page first.");
  await request({ action: "reply", text });
  display(null);
  status.textContent = "Answer sent to Unreal.";
});

(async () => {
  display(null);
  const tabs = await chrome.tabs.query({ active: true, currentWindow: true });
  tabId = tabs[0]?.id;
  if (!tabId) throw new Error("Open an LLM chat tab.");
  try {
    const result = await request({ action: "restore" });
    display(result.job);
    status.textContent = result.job ? "Pending reply for " + result.provider : "Paired: " + result.provider;
  } catch (_) { /* First pairing has no saved connection. */ }
})().catch(error => { status.textContent = error.message; });
