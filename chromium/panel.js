const form = document.querySelector("form");
const question = document.querySelector("#question");
const reply = document.querySelector("#reply");
const proposal = document.querySelector("#proposal");
const research = document.querySelector("#research");
const findProposal = document.querySelector("#find-proposal");
const findPage = document.querySelector("#find-page");
let pendingFind;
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
const operate = document.querySelector("#operate");
const approveStep = document.querySelector("#approve-step");
let pageTask;
let request;
let turns = [];
const attachments = [];

function renderAnswer(container, answer) {
    for (const fragment of answer.split(/(https?:\/\/[^\s<>()\[\]]+)/g)) {
        const address = fragment.replace(/[.,;:!?]+$/, "");
        const url = webUrl(address);
        const part = document.createElement(url && !url.username && !url.password ? "a" : "span");
        part.textContent = part.tagName === "A" ? address : fragment;
        if (part.tagName === "A") {
            part.href = url.href;
            part.target = "_blank";
            part.rel = "noopener noreferrer";
        }
        container.append(part);
        if (part.tagName === "A" && address.length !== fragment.length) {
            const punctuation = document.createElement("span");
            punctuation.textContent = fragment.slice(address.length);
            container.append(punctuation);
        }
    }
}

function showTranscript() {
    transcript.replaceChildren();
    for (const turn of turns) {
        const row = document.createElement("li");
        const label = document.createElement("strong");
        label.textContent = turn.role === "user" ? "You" : "Companion";
        const content = document.createElement("p");
        if (turn.role === "user")
            content.textContent = turn.text;
        else
            renderAnswer(content, turn.text);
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
    deals: "Find the best current Finnish deals for [product and exact configuration]. Include the official education store if available. Compare total EUR prices, stock, and eligibility. Cite each deal.",
    compare: "Compare the attached sources. Cite the source for each significant claim and identify disagreements and gaps.",
    meeting: "Summarize the attached transcript. List decisions and action items. Include owners and deadlines only when stated.",
    draft: "Draft a follow-up using the attached context. Flag any missing details I should confirm before sending."
};

starter.addEventListener("change", () => {
    const template = starters[starter.value];
    if (starter.value === "deals")
        research.checked = true;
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

function askNative(current, payload) {
    return new Promise((resolve, reject) => {
        const port = chrome.runtime.connectNative("local.waypoint.codex");
        current.ports.add(port);
        port.onMessage.addListener(message => {
            current.ports.delete(port);
            port.disconnect();
            if (message.error || typeof message.answer !== "string")
                reject(new Error(message.answer || "The local bridge returned an invalid response."));
            else
                resolve(message);
        });
        port.onDisconnect.addListener(() => {
            current.ports.delete(port);
            reject(new Error(chrome.runtime.lastError?.message || "The local Codex bridge disconnected."));
        });
        try {
            port.postMessage(payload);
        } catch (error) {
            current.ports.delete(port);
            port.disconnect();
            reject(error);
        }
    });
}

async function researchWeb(current, payload, sources) {
    const assignments = [
        ["Retailers", "Investigate independent sellers and local retailers. Exclude the manufacturer’s own store from your results."],
        ["Official stores", "Investigate the manufacturer, official store, and education or member offers where relevant. Flag any prices or eligibility you cannot verify."]
    ];
    const results = await Promise.allSettled(assignments.map(([, assignment]) => askNative(current, {
        question: assignment + "\n\n" + payload.question,
        research: true
    })));
    if (request !== current)
        return null;
    const reports = results.map((result, index) => ({
        name: assignments[index][0],
        text: result.status === "fulfilled" ? result.value.answer.slice(0, 7000)
            : "This search did not complete."
    }));
    if (results.every(result => result.status === "rejected"))
        throw new Error("Neither search finished. " + results[0].reason.message);
    reply.textContent = "Comparing the two search reports…";
    return askNative(current, {
        ...payload,
        question: ("Compare the supplied research reports. Rank verified deals, cite direct links, " +
            "and explain missing coverage. Keep configurations and eligibility distinct.\n\n" +
            payload.question).slice(0, 4000),
        sources: JSON.stringify([...reports, ...sources.slice(0, 1)]),
        research: false
    });
}

function finish(current) {
    if (request !== current)
        return false;
    request = undefined;
    ask.disabled = false;
    stop.hidden = true;
    for (const port of current.ports)
        port.disconnect();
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

    pageTask = undefined;
    approveStep.hidden = true;
    const current = { research: Boolean(research.checked), ports: new Set() };
    request = current;
    ask.disabled = true;
    stop.hidden = false;
    allowSite.hidden = true;
    skipTab.hidden = true;
    proposal.hidden = true;
    findProposal.hidden = true;
    newButton.disabled = true;
    reply.textContent = useCurrentTab ? "Reading the current tab…" : "Waiting for Codex…";
    try {
        let requestSources = [...attachments];
        if (useCurrentTab) {
            let page;
            try {
                const tab = await activeTab();
                page = await readTab(tab);
                current.tabId = tab.id;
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
        const payload = {
            question: text,
            sources: JSON.stringify(requestSources),
            previous_turns: JSON.stringify(turns.slice(-6).map(turn => ({
                role: turn.role, text: turn.text.slice(0, 1500)
            }))),
            user_instructions: instructions.value
        };
        reply.textContent = current.research ? "Searching retailers and official stores…" : "Waiting for Codex…";
        const message = current.research
            ? await researchWeb(current, payload, requestSources)
            : await askNative(current, payload);
        if (!message || !finish(current))
            return;
        turns = [...turns, { role: "user", text }, { role: "assistant", text: message.answer }].slice(-30);
        question.value = "";
        reply.textContent = "";
        showTranscript();
        chrome.storage.local.set({ transcript: turns }).catch(() => {
            reply.textContent = "Could not save the conversation.";
        });
        if (current.tabId !== undefined && typeof message.find_text === "string" && message.find_text.trim()) {
            pendingFind = { tabId: current.tabId, source: requestSources[0], text: message.find_text.slice(0, 160) };
            findPage.textContent = `Find on page: ${pendingFind.text}`;
            findProposal.hidden = false;
        }
        try {
            const url = new URL(message.open_url);
            if (["http:", "https:"].includes(url.protocol) && !url.username && !url.password) {
                destination.textContent = url.href;
                proposal.hidden = false;
            }
        } catch {
            // A reply may omit a navigation proposal.
        }
    } catch (error) {
        if (finish(current))
            reply.textContent = error.message;
    }
}

findPage.addEventListener("click", async () => {
    const action = pendingFind;
    if (findProposal.hidden || !action)
        return;
    findProposal.hidden = true;
    try {
        const tab = await activeTab();
        if (tab.id !== action.tabId || (await readTab(tab)).name !== action.source.name)
            throw new Error("Return to the page used for this request, then ask again.");
        const [result] = await chrome.scripting.executeScript({
            target: { tabId: tab.id },
            args: [action.text, action.source.name],
            func: (text, expectedPage) => {
                const url = new URL(location.href);
                url.search = "";
                url.hash = "";
                url.username = "";
                url.password = "";
                return url.href.slice(0, 500) === expectedPage && window.find(text);
            }
        });
        reply.textContent = result?.result ? "Found and selected on the page." : "That text could not be found.";
    } catch (error) {
        reply.textContent = error.message;
    }
});

function stopPageTask() {
    pageTask = undefined;
    approveStep.hidden = true;
    stop.hidden = true;
}

operate.addEventListener("click", async () => {
    const goal = question.value.trim();
    if (request || !goal) {
        if (!goal)
            question.focus();
        return;
    }
    await ready;
    if (request)
        return;
    pageTask = { goal, steps: [] };
    return planPageStep(pageTask);
});

async function planPageStep(task) {
    if (pageTask !== task || request)
        return;
    const current = { ports: new Set() };
    request = current;
    ask.disabled = true;
    operate.disabled = true;
    approveStep.hidden = true;
    stop.hidden = false;
    reply.textContent = "Inspecting the current page…";
    try {
        const tab = await activeTab();
        if (task.tabId !== undefined && task.tabId !== tab.id)
            throw new Error("Return to the task’s original tab and start again.");
        task.tabId = tab.id;
        const [snapshot] = await chrome.scripting.executeScript({
            target: { tabId: tab.id },
            func: pageAgentStep,
            args: [null, null]
        }).catch(() => { throw new Error("Waypoint couldn’t inspect this tab. Allow access to this site, then try again."); });
        if (request !== current)
            return;
        task.snapshot = snapshot.result;
        task.documentId = snapshot.documentId;
        if (!task.snapshot || !task.documentId)
            throw new Error("Chromium returned no readable page.");
        reply.textContent = "Deciding the next step…";
        const decision = await askNative(current, {
            operate_tab: true,
            question: task.goal,
            browser_state: JSON.stringify({
                page: task.snapshot.url,
                text: task.snapshot.text,
                controls: task.snapshot.controls,
                completed_steps: task.steps,
                actions_remaining: 8 - task.steps.length
            })
        });
        if (!finish(current))
            return;
        const action = decision.action;
        if (action?.kind === "done" || task.steps.length >= 8) {
            stopPageTask();
            reply.textContent = task.steps.length >= 8 ? "Stopped after eight approved actions. " + decision.answer
                : decision.answer;
            return;
        }

        const target = task.snapshot.controls.find(control => control.id === action?.target && control.kind === action.kind);
        const description = action?.kind === "scroll" && ["up", "down"].includes(action.value)
            ? `Scroll ${action.value}`
            : target?.kind === "click" ? `Click “${target.label}”`
            : target?.kind === "type" && typeof action.value === "string" && action.value.length <= 500
                ? `Type “${action.value}” into “${target.label}”` : "";
        if (!description)
            throw new Error("The agent proposed a control it could not verify.");
        task.next = { action, description };
        reply.textContent = `${decision.answer} Next step: ${description}.`;
        approveStep.hidden = false;
        stop.hidden = false;
    } catch (error) {
        if (request === current)
            finish(current);
        if (pageTask === task) {
            stopPageTask();
            reply.textContent = error.message;
            if (error.message.includes("Allow access")) {
                await refreshCurrentTab();
                allowSite.hidden = false;
            }
        }
    } finally {
        if (!request || request === current)
            operate.disabled = false;
    }
}

approveStep.addEventListener("click", async () => {
    const task = pageTask;
    if (!task?.next || request || approveStep.hidden)
        return;
    const current = { ports: new Set() };
    request = current;
    ask.disabled = true;
    operate.disabled = true;
    approveStep.hidden = true;
    const { action, description } = task.next;
    reply.textContent = description + "…";
    try {
        if ((await activeTab()).id !== task.tabId)
            throw new Error("Go back to the original tab before running this step.");
        if (request !== current)
            return;
        const [result] = await chrome.scripting.executeScript({
            target: { tabId: task.tabId, documentIds: [task.documentId] },
            args: [action, task.snapshot.id],
            func: pageAgentStep
        });
        if (result?.result?.error)
            throw new Error(result.result.error);
        await new Promise(resolve => setTimeout(resolve, 450));
        for (let attempt = 0; attempt < 30 && request === current; attempt++) {
            if ((await chrome.tabs.get(task.tabId)).status !== "loading")
                break;
            await new Promise(resolve => setTimeout(resolve, 150));
        }
        if (!finish(current))
            return;
        task.steps.push(description);
        return planPageStep(task);
    } catch (error) {
        if (finish(current)) {
            stopPageTask();
            reply.textContent = error.message;
        }
    } finally {
        if (!request)
            operate.disabled = false;
    }
});

stop.addEventListener("click", () => {
    if (request)
        finish(request);
    if (pageTask)
        stopPageTask();
    operate.disabled = false;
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
        stopPageTask();
        turns = [];
        attachments.length = 0;
        proposal.hidden = true;
        findProposal.hidden = true;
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
