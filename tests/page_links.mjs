import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import vm from "node:vm";

// A broken link in a catalog must not hide the rest of the page from either reader.
const location = new URL("https://store.example/catalog");
const links = ["https://", "https://store.example/item", "https://store.example/item#price"].map(href => ({
    href,
    innerText: "Product",
    matches: selector => selector.split(", ").some(part => part === "a" || part === "a[href]"),
    getClientRects: () => [{}],
    getBoundingClientRect: () => ({ top: 50, bottom: 60 }),
    getAttribute: () => null,
    hasAttribute: () => false,
    closest: () => null,
}));
const section = { innerText: "Available products", querySelectorAll: () => links };
const context = vm.createContext({
    URL, location, crypto: {}, innerHeight: 600,
    window: { getComputedStyle: () => ({ visibility: "visible" }) },
    document: {
        title: "Catalog", body: section, querySelector: () => section,
        querySelectorAll: selector => selector.includes("a[href]") ? links : [],
    },
});
const research = vm.runInContext(await readFile(new URL("../src/research-page.js", import.meta.url), "utf8"), context);
const evidence = research(false, true);
assert.equal(evidence.text, section.innerText);
assert.deepEqual(Array.from(evidence.links, link => link.url), ["https://store.example/item"]);

vm.runInContext(await readFile(new URL("../chromium/page-agent.js", import.meta.url), "utf8"), context);
const snapshot = context.pageAgentStep(null);
assert.equal(snapshot.text, section.innerText);
assert.deepEqual(Array.from(snapshot.controls, control => control.link),
    ["https://store.example/item", "https://store.example/item"]);
