import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { mkdtemp, rm, writeFile, readFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import { basename, join, resolve } from "node:path";
import { setTimeout as delay } from "node:timers/promises";
import vm from "node:vm";
import "./page_links.mjs";

class Element {
    events = {};
    children = [];
    value = "";
    textContent = "";
    hidden = true;
    addEventListener(name, callback) { this.events[name] = callback; }
    append(...children) { this.children.push(...children); }
    replaceChildren() { this.children.length = 0; }
}

// The Mac development container has the Linux bridge but no Node runtime.
// Put only the fixture under the existing read-only /src mount in that case.
const containerBridge = process.env.WAYPOINT_TEST_CONTAINER_BRIDGE === "1";
const temp = await mkdtemp(join(containerBridge ? resolve("build") : tmpdir(), "waypoint-test-"));
function startBridge() {
    if (containerBridge) {
        return spawn("docker", ["exec", "-i", "waypoint-build", "sh", "-ec",
            'test -x "$1/codex" && PATH="$1:/usr/bin" exec /home/builder/build/waypoint-native',
            "fixture", "/src/build/" + basename(temp)]);
    }
    return spawn("./build/waypoint-native", { env: { ...process.env, PATH: temp + ":" + process.env.PATH } });
}
try {
    await writeFile(join(temp, "codex"), `#!/usr/bin/env python3
import json, sys
from pathlib import Path
request = json.loads(sys.stdin.read().split("\\n", 1)[1])
question = request["question"]
if request.get("question", "").startswith("Investigate "):
    assert 'web_search="live"' in sys.argv
    result = {"answer": "Fixture search result", "open_url": "", "find_text": ""}
elif question.startswith("Compare the supplied research reports."):
    assert 'web_search="disabled"' in sys.argv
    reports = json.loads(request["sources"])
    assert [r["name"] for r in reports] == ["Retailers", "Official stores"]
    assert all(r["text"] == "Fixture search result" for r in reports)
    result = {"answer": "Verified comparison.", "open_url": "", "find_text": ""}
elif question == "Compare sources":
    sources = json.loads(request["sources"])
    assert sources == [{"name": "https://example.com/", "text": "Site fixture"},
                       {"name": "sample.txt", "text": "File fixture"}]
    assert request["user_instructions"] == "Keep the units."
    result = {"answer": "Comparison complete.", "open_url": "https://example.com/next", "find_text": "Site fixture"}
elif question == "Follow up":
    sources = json.loads(request["sources"])
    assert sources[0] == {"name": "https://second.example/", "text": "Second tab fixture"}
    history = json.loads(request["previous_turns"])
    assert history[-1]["text"] == "Comparison complete."
    result = {"answer": "Follow-up complete.", "open_url": "file:///etc/passwd"}
else:
    assert question == "This should require page access"
    assert all(source["name"] != "https://second.example/" for source in json.loads(request["sources"]))
    result = {"answer": "Sent without the current tab.", "open_url": ""}
output = sys.argv[sys.argv.index("--output-last-message") + 1]
Path(output).write_text(json.dumps(result))
`, { mode: 0o700 });
    const elements = new Map();
    const settings = {};
    const opened = [];
    let exported;
    let activeTabId = 8;
    let nativeRequests = 0;
    const permissions = [];
    const tabChanged = { addListener() {} };
    const context = {
        URL: class extends URL {
            static createObjectURL(blob) { exported = blob; return "blob:test"; }
            static revokeObjectURL() {}
        },
        Blob, setTimeout, confirm: () => true,
        document: {
            querySelector(selector) {
                if (!elements.has(selector))
                    elements.set(selector, new Element());
                return elements.get(selector);
            },
            createElement() { return Object.assign(new Element(), { click() {} }); }
        },
        chrome: {
            storage: { local: {
                get: async () => ({ ...settings }),
                set: async items => Object.assign(settings, items),
                remove: async key => { delete settings[key]; }
            }},
            tabs: {
                query: async () => [{ id: activeTabId, url: permissions.length ? "https://denied.example/page" : undefined }],
                onActivated: tabChanged,
                onUpdated: tabChanged,
                create: async tab => opened.push(tab.url)
            },
            permissions: { request: async grant => { permissions.push(JSON.parse(JSON.stringify(grant))); return true; } },
            scripting: { executeScript: async ({ target, args }) => {
                if (args) {
                    assert.deepEqual(Array.from(args), ["Site fixture", "https://example.com/"]);
                    return [{ result: true }];
                }
                if (target.tabId === 10)
                    throw new Error("Permission denied");
                const result = target.tabId === 9
                    ? { name: "https://second.example/", text: "Second tab fixture" }
                    : { name: "https://example.com/", text: "Site fixture" };
                return [{ result }];
            } },
            runtime: {
                connectNative(name) {
                    assert.equal(name, "local.waypoint.codex");
                    nativeRequests++;
                    const proc = startBridge();
                    const chunks = [];
                    proc.stdout.on("data", data => chunks.push(data));
                    let onMessage;
                    let onDisconnect;
                    proc.on("close", () => {
                        const payload = Buffer.concat(chunks);
                        if (payload.length >= 4) {
                            assert.equal(payload.readUInt32LE(), payload.length - 4);
                            onMessage(JSON.parse(payload.subarray(4)));
                        }
                        onDisconnect();
                    });
                    return {
                        disconnect: () => proc.stdin.end(),
                        onMessage: { addListener: fn => { onMessage = fn; } },
                        onDisconnect: { addListener: fn => { onDisconnect = fn; } },
                        postMessage(item) {
                            const data = Buffer.from(JSON.stringify(item));
                            const size = Buffer.alloc(4);
                            size.writeUInt32LE(data.length);
                            proc.stdin.write(Buffer.concat([size, data]));
                        }
                    };
                }
            }
        }
    };
    vm.runInNewContext(await readFile("chromium/panel.js", "utf8"), context);
    const el = key => elements.get(key);
    const waitFor = async predicate => {
        for (let attempt = 0; attempt < 100; attempt++) {
            if (predicate()) return;
            await delay(25);
        }
        assert.fail("Timed out waiting for the companion");
    };
    el("#include-current").checked = true;
    await el("#capture").events.click();
    el("#file").files = [{ name: "sample.txt", size: 12, text: async () => "File fixture" }];
    await el("#file").events.change();
    el("#instructions").value = "Keep the units.";
    el("#instructions").events.change();
    const submit = async text => {
        el("#question").value = text;
        await el("form").events.submit({ preventDefault() {} });
        await waitFor(() => el("#ask").disabled === false);
    };
    await submit("Compare sources");
    assert.equal(settings.transcript.at(-1).text, "Comparison complete.");
    assert.equal(opened.length, 0);
    await el("#find-page").events.click();
    assert.match(el("#reply").textContent, /Found and selected/);
    await el("#open").events.click();
    assert.deepEqual(opened, ["https://example.com/next"]);
    activeTabId = 9;
    await submit("Follow up");
    assert.equal(settings.transcript.at(-1).text, "Follow-up complete.");
    assert.equal(el("#proposal").hidden, true);
    activeTabId = 10;
    await submit("This should require page access");
    assert.equal(nativeRequests, 2);
    assert.match(el("#reply").textContent, /Allow access/);
    assert.equal(el("#skip-tab").hidden, false);
    await el("#allow-site").events.click();
    assert.equal(el("#allow-site").textContent, "Allow denied.example");
    await el("#allow-site").events.click();
    assert.deepEqual(permissions, [{ permissions: ["tabs"] }, { origins: ["https://denied.example/*"] }]);
    assert.match(el("#reply").textContent, /draft is ready/);
    await el("#skip-tab").events.click();
    await waitFor(() => el("#ask").disabled === false);
    assert.equal(nativeRequests, 3);
    assert.equal(el("#skip-tab").hidden, true);
    assert.equal(settings.transcript.at(-1).text, "Sent without the current tab.");
    el("#export").events.click();
    assert.match(await exported.text(), /Follow-up complete/);
    await el("#new").events.click();
    assert.equal(settings.transcript, undefined);
    assert.equal(el("#sources").children.length, 0);
    el("#research").checked = true;
    el("#include-current").checked = false;
    await submit("Find a laptop in Finnish stores");
    assert.equal(nativeRequests, 6);
    assert.equal(settings.transcript.at(-1).text, "Verified comparison.");
    console.log("Chromium panel workflow passed with simulated browser APIs and Codex.");
} finally {
    await rm(temp, { recursive: true, force: true });
}
