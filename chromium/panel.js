const form = document.querySelector("form");
const question = document.querySelector("#question");
const reply = document.querySelector("#reply");
const proposal = document.querySelector("#proposal");
const destination = document.querySelector("#destination");
const ask = document.querySelector("#ask");
const stop = document.querySelector("#stop");
const allowSite = document.querySelector("#allow-site");
const skipTab = document.querySelector("#skip-tab");
const capture = document.querySelector("#capture");
const file = document.querySelector("#file");
const instructions = document.querySelector("#instructions");
const sources = document.querySelector("#sources");
const transcript = document.querySelector("#transcript");
const exportButton = document.querySelector("#export");
const starter = document.querySelector("#starter");
const newButton = document.querySelector("#new");
const includeCurrent = document.querySelector("#include-current");
const currentTab = document.querySelector("#current-tab");
const listTabs = document.querySelector("#list-tabs");
const tabPicker = document.querySelector("#tab-picker");
const addTab = document.querySelector("#add-tab");
let selectableTabs = [];
let tabRefresh = 0;
let currentSite;
let request;
let turns = [];
const attachments = [];

function showTranscript() {
    transcript.replaceChildren();
    for (const turn of turns) {
        const row = document.createElement("li");
        const label = document.createElement("strong");
        label.textContent = turn.role === "user" ? "You" : "Companion";
        const content = document.createElement("p");
        content.textContent = turn.text;
        row.append(label, content);
        transcript.append(row);
    }
    exportButton.disabled = !turns.length;
    newButton.disabled = !turns.length || Boolean(request);
}

function showSources() {
    sources.replaceChildren();
    for (const source of attachments) {
        const row = document.createElement("li");
        const label = document.createElement("span");
        label.textContent = source.name + " ";
        const remove = document.createElement("button");
        remove.type = "button";
        remove.textContent = "Remove";
        remove.addEventListener("click", () => {
            attachments.splice(attachments.indexOf(source), 1);
            showSources();
        });
        row.append(label, remove);
        sources.append(row);
    }
}

function addSource(source) {
    if (attachments.length >= 4) {
        reply.textContent = "Remove a source before adding another.";
        return;
    }
    attachments.push(source);
    showSources();
}

const ready = chrome.storage.local.get(["transcript", "instructions"]).then(saved => {
    turns = Array.isArray(saved.transcript) ? saved.transcript : [];
    instructions.value = saved.instructions || "";
    showTranscript();
}).catch(() => { reply.textContent = "Could not load saved conversation."; });

const starters = {
    compare: "Compare the attached sources. Cite the source for each significant claim and identify disagreements and gaps.",
    meeting: "Summarize the attached transcript. List decisions and action items. Include owners and deadlines only when stated.",
    draft: "Draft a follow-up using the attached context. Flag any missing details I should confirm before sending."
};

starter.addEventListener("change", () => {
    const template = starters[starter.value];
    starter.value = "";
    if (!template)
        return;
    question.value = [question.value.trim(), template].filter(Boolean).join("\n\n").slice(0, 4000);
    question.focus();
});

instructions.addEventListener("change", () => {
    chrome.storage.local.set({ instructions: instructions.value }).catch(() => {
        reply.textContent = "Could not save instructions.";
    });
});

async function activeTab() {
    const [tab] = await chrome.tabs.query({ active: true, currentWindow: true });
    if (tab?.id === undefined)
        throw new Error("Open a web page first.");
    return tab;
}

function webUrl(value) {
    try {
        const url = new URL(value);
        return ["http:", "https:"].includes(url.protocol) ? url : null;
    } catch {
        return null;
    }
}

async function refreshCurrentTab() {
    const revision = ++tabRefresh;
    currentSite = undefined;
    try {
        const tab = await activeTab();
        const url = webUrl(tab.url);
        if (revision !== tabRefresh)
            return;
        currentSite = url;
        allowSite.textContent = url ? `Allow ${url.hostname}` : "Identify current site";
        currentTab.textContent = url ? (tab.title || url.hostname)
            : "Open an HTTP or HTTPS page to include it.";
    } catch {
        if (revision === tabRefresh)
            currentTab.textContent = "Current tab unavailable.";
    }
}

chrome.tabs.onActivated.addListener(refreshCurrentTab);
chrome.tabs.onUpdated.addListener((_, change, tab) => {
    if (tab.active && (change.url || change.title || change.status === "complete"))
        refreshCurrentTab();
});
refreshCurrentTab();

async function readTab(tab) {
    if (tab.url && !webUrl(tab.url))
        throw new Error("This tab cannot be read. Open a web page or turn off Include current tab.");
    const [entry] = await chrome.scripting.executeScript({
        target: { tabId: tab.id },
        func: () => {
            if (!["http:", "https:"].includes(location.protocol))
                return null;
            const url = new URL(location.href);
            url.search = "";
            url.hash = "";
            url.username = "";
            url.password = "";
            return { name: url.href.slice(0, 500), text: document.body?.innerText.slice(0, 4500) ?? "" };
        }
    }).catch(() => {
        const error = new Error("Waypoint couldn’t read this tab. Allow access below or send without this tab.");
        error.name = "TabAccessError";
        throw error;
    });
    if (!entry?.result?.text?.trim())
        throw new Error("No readable page text. Wait for the page to load or turn off Include current tab.");
    return entry.result;
}

capture.addEventListener("click", async () => {
    try {
        addSource(await readTab(await activeTab()));
    } catch (error) {
        reply.textContent = error.message;
    }
});

listTabs.addEventListener("click", async () => {
    try {
        if (!await chrome.permissions.request({ permissions: ["tabs"] })) {
            reply.textContent = "Tab list access was declined.";
            return;
        }
        selectableTabs = (await chrome.tabs.query({ currentWindow: true }))
            .filter(tab => !tab.active && webUrl(tab.url));
        tabPicker.replaceChildren();
        for (const [index, tab] of selectableTabs.entries()) {
            const option = document.createElement("option");
            option.value = String(index);
            option.textContent = tab.title || webUrl(tab.url).hostname;
            tabPicker.append(option);
        }
        tabPicker.hidden = addTab.hidden = !selectableTabs.length;
        if (!selectableTabs.length)
            reply.textContent = "There are no other web tabs in this window.";
    } catch (error) {
        reply.textContent = error.message;
    }
});

addTab.addEventListener("click", async () => {
    const tab = selectableTabs[tabPicker.selectedIndex];
    if (!tab)
        return;
    const url = webUrl(tab.url);
    try {
        if (!await chrome.permissions.request({ origins: [`${url.protocol}//${url.hostname}/*`] })) {
            reply.textContent = "Page access was declined.";
            return;
        }
        const selected = await chrome.tabs.get(tab.id);
        if (selected.url !== tab.url || selected.pendingUrl) {
            reply.textContent = "That tab changed. Choose it again to attach its current page.";
            return;
        }
        addSource(await readTab(selected));
    } catch (error) {
        reply.textContent = error.message;
    }
});

file.addEventListener("change", async () => {
    const selected = file.files[0];
    file.value = "";
    if (!selected)
        return;
    if (selected.size > 65536) {
        reply.textContent = "Choose a text file smaller than 64 KiB.";
        return;
    }
    try {
        addSource({ name: selected.name, text: (await selected.text()).slice(0, 4500) });
    } catch {
        reply.textContent = "Could not read the file.";
    }
});

function finish(current) {
    if (request !== current)
        return false;
    request = undefined;
    ask.disabled = false;
    stop.hidden = true;
    current.port?.disconnect();
    showTranscript();
    return true;
}

form.addEventListener("submit", event => {
    event.preventDefault();
    return send(includeCurrent.checked);
});

question.addEventListener("keydown", event => {
    if (event.key === "Enter" && !event.shiftKey && !event.isComposing) {
        event.preventDefault();
        form.requestSubmit();
    }
});

skipTab.addEventListener("click", () => send(false));
includeCurrent.addEventListener("change", () => {
    allowSite.hidden = true;
    skipTab.hidden = true;
});

allowSite.addEventListener("click", async () => {
    const site = currentSite;
    try {
        if (!site) {
            if (!await chrome.permissions.request({ permissions: ["tabs"] })) {
                reply.textContent = "Tab details access was declined.";
                return;
            }
            await refreshCurrentTab();
            reply.textContent = currentSite ? "Choose Allow to grant access to this site."
                : "This tab cannot be read. Open a web page or send without this tab.";
            allowSite.hidden = !currentSite;
            return;
        }
        if (!await chrome.permissions.request({ origins: [`${site.protocol}//${site.hostname}/*`] })) {
            reply.textContent = "Site access was declined.";
            return;
        }
        await refreshCurrentTab();
        if (currentSite?.origin !== site.origin) {
            reply.textContent = "The active site changed. Ask again from the tab you want to use.";
            return;
        }
        allowSite.hidden = true;
        reply.textContent = "Site access granted. Your draft is ready to send.";
    } catch (error) {
        reply.textContent = error.message;
    }
});

async function send(useCurrentTab) {
    await ready;
    const text = question.value.trim();
    if (request || !text)
        return;

    const current = {};
    request = current;
    ask.disabled = true;
    stop.hidden = false;
    allowSite.hidden = true;
    skipTab.hidden = true;
    proposal.hidden = true;
    newButton.disabled = true;
    reply.textContent = useCurrentTab ? "Reading the current tab…" : "Waiting for Codex…";
    try {
        let requestSources = [...attachments];
        if (useCurrentTab) {
            let page;
            try {
                page = await readTab(await activeTab());
            } catch (error) {
                if (finish(current)) {
                    reply.textContent = error.message;
                    skipTab.hidden = false;
                    allowSite.hidden = error.name !== "TabAccessError";
                }
                return;
            }
            if (request !== current)
                return;
            requestSources = [page, ...requestSources.filter(source => source.name !== page.name || source.text !== page.text)];
        }
        reply.textContent = "Waiting for Codex…";
        const port = chrome.runtime.connectNative("local.waypoint.codex");
        current.port = port;
        port.onMessage.addListener(message => {
            if (!finish(current))
                return;
            if (message.error || typeof message.answer !== "string") {
                reply.textContent = message.answer || "The local bridge returned an invalid response.";
                return;
            }
            turns = [...turns, { role: "user", text }, { role: "assistant", text: message.answer }].slice(-30);
            question.value = "";
            reply.textContent = "";
            showTranscript();
            chrome.storage.local.set({ transcript: turns }).catch(() => {
                reply.textContent = "Could not save the conversation.";
            });
            try {
                const url = new URL(message.open_url);
                if (["http:", "https:"].includes(url.protocol) && !url.username && !url.password) {
                    destination.textContent = url.href;
                    proposal.hidden = false;
                }
            } catch {
                // A reply may omit a navigation proposal.
            }
        });
        port.onDisconnect.addListener(() => {
            const details = chrome.runtime.lastError?.message;
            if (finish(current))
                reply.textContent = details || "The local Codex bridge disconnected.";
        });
        port.postMessage({
            question: text,
            sources: JSON.stringify(requestSources),
            previous_turns: JSON.stringify(turns.slice(-6).map(turn => ({
                role: turn.role, text: turn.text.slice(0, 1500)
            }))),
            user_instructions: instructions.value
        });
    } catch (error) {
        if (finish(current))
            reply.textContent = error.message;
    }
}

stop.addEventListener("click", () => {
    if (request && finish(request))
        reply.textContent = "Stopped.";
});

document.querySelector("#open").addEventListener("click", async () => {
    if (!proposal.hidden) {
        try {
            await chrome.tabs.create({ url: destination.textContent });
            proposal.hidden = true;
        } catch {
            reply.textContent = "Could not open the suggested page.";
        }
    }
});

newButton.addEventListener("click", async () => {
    if (request || !confirm("Clear the saved conversation and its attached sources?"))
        return;
    try {
        await chrome.storage.local.remove("transcript");
        turns = [];
        attachments.length = 0;
        proposal.hidden = true;
        reply.textContent = "";
        allowSite.hidden = true;
        skipTab.hidden = true;
        showTranscript();
        showSources();
    } catch {
        reply.textContent = "Could not clear the conversation.";
    }
});

exportButton.addEventListener("click", () => {
    const markdown = turns.map(turn => `## ${turn.role === "user" ? "You" : "Companion"}\n\n${turn.text}`).join("\n\n");
    const url = URL.createObjectURL(new Blob([markdown], { type: "text/markdown" }));
    const link = document.createElement("a");
    link.href = url;
    link.download = "waypoint-conversation.md";
    link.click();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
});
