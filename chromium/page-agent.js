// Chromium serializes this function into the extension's isolated world.
function pageAgentStep(action, snapshotId) {
    if (!["http:", "https:"].includes(location.protocol))
        throw new Error("Open an HTTP or HTTPS page first.");

    function isSameSite(address) {
        try {
            return new URL(address, location.href).origin === location.origin;
        } catch {
            return false;
        }
    }

    function needsReview(element, label) {
        const sensitive = /(?:^|[\s_/-])(buy now|purchase|checkout|place order|pay|send|publish|post|delete|remove account|sign out|log out|kirjaudu|uloskirjaudu|osta|maksa|lähetä|poista|tilaa|köp|betala|skicka|radera)(?:$|[\s_/-])/i;
        if (sensitive.test([label, element.name, element.pathname].join(" ")))
            return true;
        if (element.matches("a[href]"))
            return !isSameSite(element.href);
        const form = element.form;
        if (form && element.type === "submit") {
            const method = element.getAttribute("formmethod") || form.method;
            const address = element.getAttribute("formaction") || form.action;
            return method.toLowerCase() !== "get" || !isSameSite(address);
        }
        return false;
    }

    function describe(element) {
        const label = (element.getAttribute("aria-label") || element.labels?.[0]?.innerText ||
            element.innerText || element.placeholder || element.getAttribute("title") ||
            (element.matches("input[type=submit], input[type=button]") ? element.value : ""))
            .trim().replace(/\s+/g, " ").slice(0, 120);
        const visible = element.getClientRects().length && getComputedStyle(element).visibility === "visible"
            && !element.matches(":disabled, [aria-disabled=true]") && !element.closest("[inert], [hidden]");
        if (!visible || !label)
            return null;
        const reviewRequired = needsReview(element, label);
        if (element.matches("textarea, input") &&
            (element.matches("textarea, input:not([type]), input[type=text], input[type=search]")) &&
            !element.readOnly &&
            !/password|passcode|token|payment|credit.card|card.number|one.time|otp|cvc|cvv/i.test(
                [label, element.name, element.autocomplete].join(" ")))
            return { kind: "type", label, reviewRequired };
        if (element.matches("select") && !element.multiple) {
            const options = Array.from(element.options).filter(option => !option.disabled && !option.closest("optgroup:disabled"))
                .slice(0, 20).map(option => ({ label: option.label.slice(0, 70), value: option.value.slice(0, 120) }));
            return { kind: "select", label, options, selected: element.value.slice(0, 120), reviewRequired };
        }
        if (element.matches("input[type=checkbox], input[type=radio]"))
            return { kind: "click", label, checked: element.checked, reviewRequired };
        if (element.matches("a[href], button, input[type=submit], input[type=button], [role=button], [role=tab], summary")) {
            if (element.matches("a[href]") && !/^https?:/.test(element.href))
                return null;
            if (element.matches("a[href]")) {
                const url = new URL(element.href);
                url.username = url.password = url.search = url.hash = "";
                return { kind: "click", label, link: url.href.slice(0, 300), reviewRequired };
            }
            return { kind: "click", label, reviewRequired };
        }
        return null;
    }

    if (!action) {
        const targets = new Map();
        const controls = [];
        const candidates = Array.from(document.querySelectorAll(
            "button,[role=button],[role=tab],summary,input,textarea,select,a[href]"));
        function priority(element) {
            const rect = element.getBoundingClientRect();
            const onScreen = rect.bottom > 0 && rect.top < innerHeight;
            return (onScreen ? 0 : 2) + (element.matches("a") ? 1 : 0);
        }
        const ordered = candidates.map(element => ({ element, priority: priority(element) }))
            .sort((a, b) => a.priority - b.priority);
        for (const { element } of ordered) {
            const control = describe(element);
            if (!control)
                continue;
            const id = controls.length + 1;
            targets.set(id, { element, ...control, href: element.href });
            controls.push({ id, ...control });
            if (controls.length >= 70)
                break;
        }
        const id = crypto.randomUUID?.() || Math.random().toString(36);
        globalThis.waypointPageSnapshot = { id, targets, url: location.href };
        const url = new URL(location.href);
        url.username = url.password = url.search = url.hash = "";
        return { id, url: url.href, text: document.body?.innerText.slice(0, 8500) || "", controls };
    }

    const snapshot = globalThis.waypointPageSnapshot;
    if (snapshot?.id !== snapshotId || snapshot.url !== location.href)
        return { error: "The page changed. Start the task again to inspect the new page." };
    if (action.kind === "scroll" && ["up", "down"].includes(action.value)) {
        window.scrollBy(0, (action.value === "down" ? 1 : -1) * Math.round(innerHeight * 0.8));
        return { done: true };
    }

    const target = snapshot.targets.get(action.target);
    const current = target && describe(target.element);
    if (!target?.element.isConnected || current?.kind !== action.kind ||
        current.label !== target.label || target.href !== target.element.href || current.checked !== target.checked)
        return { error: "The proposed control changed. Start the task again to inspect it." };

    if (action.automatic && current.reviewRequired)
        return { reviewRequired: true };

    if (action.kind === "click") {
        target.element.scrollIntoView({ block: "center" });
        target.element.click();
    } else if (action.kind === "select" && typeof action.value === "string" &&
        current.selected === target.selected && target.options.some(option => option.value === action.value) &&
        current.options.some(option => option.value === action.value)) {
        const element = target.element;
        element.value = action.value;
        if (element.value !== action.value)
            return { error: "That option changed before it could be selected." };
        element.dispatchEvent(new Event("input", { bubbles: true }));
        element.dispatchEvent(new Event("change", { bubbles: true }));
    } else if (action.kind === "type" && typeof action.value === "string" && action.value.length <= 500) {
        target.element.focus();
        const prototype = target.element instanceof HTMLTextAreaElement
            ? HTMLTextAreaElement.prototype : HTMLInputElement.prototype;
        Object.getOwnPropertyDescriptor(prototype, "value").set.call(target.element, action.value);
        target.element.dispatchEvent(new Event("input", { bubbles: true }));
        target.element.dispatchEvent(new Event("change", { bubbles: true }));
    } else {
        return { error: "This action is unavailable." };
    }
    return { done: true };
}
