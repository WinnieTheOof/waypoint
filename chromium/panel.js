const form = document.querySelector("form");
const question = document.querySelector("#question");
const reply = document.querySelector("#reply");
const include = document.querySelector("#include");
const proposal = document.querySelector("#proposal");
const destination = document.querySelector("#destination");
const ask = document.querySelector("#ask");
const stop = document.querySelector("#stop");
let request;

function finish(current) {
    if (request !== current)
        return false;
    request = undefined;
    ask.disabled = false;
    stop.hidden = true;
    current.port?.disconnect();
    return true;
}

form.addEventListener("submit", async event => {
    event.preventDefault();
    const text = question.value.trim();
    if (request || !text)
        return;

    const current = {};
    request = current;
    ask.disabled = true;
    stop.hidden = false;
    proposal.hidden = true;
    reply.textContent = "Waiting for Codex…";
    const input = { question: text };
    try {
        if (include.checked) {
            const [tab] = await chrome.tabs.query({ active: true, currentWindow: true });
            if (!tab?.id)
                throw new Error("Open a web page first.");
            const [result] = await chrome.scripting.executeScript({
                target: { tabId: tab.id },
                func: () => {
                    if (!["http:", "https:"].includes(location.protocol))
                        return null;
                    const url = new URL(location.href);
                    url.search = "";
                    url.hash = "";
                    url.username = "";
                    url.password = "";
                    return { page: url.href, content: document.body?.innerText.slice(0, 14000) ?? "" };
                }
            }).catch(() => {
                throw new Error("Click Waypoint’s toolbar icon on this tab to grant page access.");
            });
            if (!result?.result)
                throw new Error("Waypoint can read ordinary HTTP and HTTPS pages.");
            Object.assign(input, result.result);
        }
        if (request !== current)
            return;

        const port = chrome.runtime.connectNative("local.waypoint.codex");
        current.port = port;
        port.onMessage.addListener(message => {
            if (!finish(current))
                return;
            reply.textContent = message.answer;
            if (message.open_url) {
                const url = new URL(message.open_url);
                if (["http:", "https:"].includes(url.protocol) && !url.username && !url.password) {
                    destination.textContent = url.href;
                    proposal.hidden = false;
                }
            }
        });
        port.onDisconnect.addListener(() => {
            const details = chrome.runtime.lastError?.message;
            if (finish(current))
                reply.textContent = details || "The local Codex bridge disconnected.";
        });
        port.postMessage(input);
    } catch (error) {
        if (finish(current))
            reply.textContent = error.message;
    }
});

stop.addEventListener("click", () => {
    if (request && finish(request))
        reply.textContent = "Stopped.";
});

document.querySelector("#open").addEventListener("click", async () => {
    if (!proposal.hidden) {
        await chrome.tabs.create({ url: destination.textContent });
        proposal.hidden = true;
    }
});
