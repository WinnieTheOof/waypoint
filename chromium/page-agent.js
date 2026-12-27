// Chromium serializes this function into the extension's isolated world.
function pageAgentStep(action, snapshotId) {
    function removeOverlayFrom(doc) {
        if (!doc)
            return;
        try {
            for (const node of Array.from(doc.querySelectorAll("[data-waypoint-overlay='1']")))
                node.remove();
        } catch {
            // Ignore detached or inaccessible documents.
        }
    }

    function removeOverlay() {
        removeOverlayFrom(document);
        for (const frame of Array.from(document.querySelectorAll("iframe"))) {
            try {
                if (frame.contentDocument && frame.contentDocument.location?.origin === location.origin)
                    removeOverlayFrom(frame.contentDocument);
            } catch {
                // Cross-origin iframe.
            }
        }
    }

    if (action?.kind === "clear_highlight") {
        removeOverlay();
        return { done: true };
    }

    if (!["http:", "https:"].includes(location.protocol))
        throw new Error("Open an HTTP or HTTPS page first.");

    const SAFE_KEYS = new Set(["Enter", "Escape", "Tab", "ArrowDown", "ArrowUp", "Space"]);
    const CONTROL_SELECTOR = [
        "button", "[role=button]", "[role=tab]", "[role=option]", "[role=menuitem]",
        "[role=checkbox]", "[role=switch]", "[role=radio]", "[role=link]",
        "[role=textbox]", "[role=combobox]", "[contenteditable=true]", "[contenteditable='']",
        "summary", "input", "textarea", "select", "a[href]"
    ].join(",");

    function isSameSite(address) {
        try {
            return new URL(address, location.href).origin === location.origin;
        } catch {
            return false;
        }
    }

    function needsReview(element, label) {
        const sensitive = /(?:^|[^\p{L}\p{N}])(buy|purchase|checkout|place order|confirm order|order now|pay|payment|subscribe|transfer|send|submit|publish|post|delete|remove account|sign (in|out|up)|log (in|out)|login|logout|password|passkey|username|security|two factor|2fa|account settings|save changes|update account|create account|create event|save event|book|reserve|kirjaudu|uloskirjaudu|osta|maksa|lähetä|poista|tilaa|köp|betala|skicka|radera)(?:$|[^\p{L}\p{N}])/iu;
        const text = [label, element.name, element.id, element.pathname, element.autocomplete]
            .join(" ").replace(/([a-z])([A-Z])/g, "$1 $2").replace(/[_-]+/g, " ");
        if (sensitive.test(text))
            return true;
        if (element.matches("a[href]"))
            return !isSameSite(element.href);
        const form = element.form;
        // Even a same-origin GET submission can send a user's data.
        if (form && (element.type === "submit" || element.type === "image" ||
            form.querySelector('input[type=password], [autocomplete^="cc-"], [autocomplete="one-time-code"]')))
            return true;
        return false;
    }

    function isContentEditableControl(element) {
        if (element.matches("input, textarea, select"))
            return false;
        if (element.isContentEditable)
            return true;
        const role = (element.getAttribute("role") || "").toLowerCase();
        return (role === "textbox" || role === "combobox") && element.getAttribute("contenteditable") !== "false";
    }

    function labelFor(element) {
        const labelledBy = element.getAttribute("aria-labelledby");
        let byText = "";
        if (labelledBy && element.ownerDocument) {
            byText = labelledBy.split(/\s+/).map(id => element.ownerDocument.getElementById(id)?.innerText || "")
                .filter(Boolean).join(" ");
        }
        return (element.getAttribute("aria-label") || byText || element.labels?.[0]?.innerText ||
            element.placeholder || element.getAttribute("title") ||
            (element.matches("input[type=submit], input[type=button]") ? element.value : "") ||
            (!isContentEditableControl(element) ? element.innerText : ""))
            .trim().replace(/\s+/g, " ").slice(0, 120);
    }

    function isSecretField(element, label) {
        return /password|passcode|token|payment|credit.card|card.number|one.time|otp|cvc|cvv/i.test(
            [label, element.name, element.autocomplete, element.id].join(" "));
    }

    function available(element) {
        const win = element.ownerDocument?.defaultView || window;
        const style = win.getComputedStyle(element);
        return style.display !== "none" && style.visibility === "visible"
            && !element.matches(":disabled, [aria-disabled=true]") && !element.closest("[inert], [hidden]")
            && element.getClientRects().length > 0;
    }

    function describe(element, inspected = false) {
        if (!inspected && !available(element))
            return null;
        const label = labelFor(element);
        if (!label)
            return null;
        const reviewRequired = needsReview(element, label);

        if (element.matches("textarea, input") &&
            element.matches("textarea, input:not([type]), input[type=text], input[type=search], input[type=number], input[type=date], input[type=time], input[type=datetime-local], input[type=url], input[type=email]") &&
            !element.readOnly && !isSecretField(element, label)) {
            const inputType = element.tagName === "TEXTAREA" ? "textarea" : (element.type || "text").toLowerCase();
            const currentVal = String(element.value || "").slice(0, 120);
            const control = { kind: "type", label, inputType, reviewRequired };
            if (currentVal)
                control.value = currentVal;
            return control;
        }

        if (isContentEditableControl(element) && !isSecretField(element, label)) {
            const currentVal = String(element.textContent || "").trim().slice(0, 120);
            const control = { kind: "type", label, inputType: "contenteditable", reviewRequired };
            if (currentVal)
                control.value = currentVal;
            return control;
        }

        if (element.matches("select") && !element.multiple) {
            const options = Array.from(element.options).filter(option => !option.disabled && !option.closest("optgroup:disabled"))
                .slice(0, 20).map(option => ({ label: option.label.slice(0, 70), value: option.value.slice(0, 120) }));
            return { kind: "select", label, options, selected: element.value.slice(0, 120), reviewRequired };
        }

        if (element.matches("input[type=checkbox], input[type=radio], [role=checkbox], [role=switch], [role=radio]")) {
            const checked = element.matches("input")
                ? Boolean(element.checked)
                : element.getAttribute("aria-checked") === "true";
            return { kind: "click", label, checked, reviewRequired };
        }

        if (element.matches("a[href], button, input[type=submit], input[type=button], [role=button], [role=tab], [role=option], [role=menuitem], [role=link], summary")) {
            if (element.matches("a[href]") && !/^https?:/.test(element.href))
                return null;
            if (element.matches("a[href]")) {
                let url;
                try {
                    url = new URL(element.href);
                } catch {
                    return null;
                }
                url.username = url.password = url.search = url.hash = "";
                return { kind: "click", label, link: url.href.slice(0, 300), reviewRequired };
            }
            const control = { kind: "click", label, reviewRequired };
            if (element.hasAttribute("aria-expanded"))
                control.expanded = element.getAttribute("aria-expanded") === "true";
            if (element.hasAttribute("aria-selected"))
                control.selected = element.getAttribute("aria-selected") === "true";
            return control;
        }
        return null;
    }

    function collectFromRoot(root, seen, out, texts, depth) {
        if (!root || depth > 3)
            return;
        let nodes = [];
        try {
            nodes = Array.from(root.querySelectorAll(CONTROL_SELECTOR));
        } catch {
            nodes = [];
        }
        for (const el of nodes) {
            if (!seen.has(el)) {
                seen.add(el);
                out.push(el);
            }
        }
        // Traverse open shadow roots inside this root.
        let all = [];
        try {
            all = Array.from(root.querySelectorAll("*"));
        } catch {
            all = [];
        }
        for (const el of all) {
            if (el.shadowRoot)
                collectFromRoot(el.shadowRoot, seen, out, texts, depth + 1);
            if (el.tagName === "IFRAME") {
                try {
                    const frameDoc = el.contentDocument;
                    if (frameDoc && frameDoc.location && frameDoc.location.origin === location.origin) {
                        const frameText = frameDoc.body?.innerText?.trim();
                        if (frameText)
                            texts.push(frameText.slice(0, 3000));
                        collectFromRoot(frameDoc, seen, out, texts, depth + 1);
                    }
                } catch {
                    // Cross-origin iframe: skip safely.
                }
            }
        }
    }

    function showOverlay(element, caption, autoClearMs) {
        if (!element || !element.isConnected)
            return false;
        const doc = element.ownerDocument || document;
        const win = doc.defaultView || window;
        removeOverlay();
        try {
            element.scrollIntoView({ block: "center", inline: "nearest" });
        } catch {
            // Ignore scroll errors.
        }
        const rect = element.getBoundingClientRect();
        if (!rect.width && !rect.height)
            return false;
        const pad = 4;
        const top = Math.max(0, rect.top - pad);
        const left = Math.max(0, rect.left - pad);
        const width = Math.max(12, rect.width + pad * 2);
        const height = Math.max(12, rect.height + pad * 2);

        const box = doc.createElement("div");
        box.setAttribute("data-waypoint-overlay", "1");
        box.setAttribute("aria-hidden", "true");
        box.style.cssText = [
            "position:fixed",
            "pointer-events:none",
            "z-index:2147483647",
            "box-sizing:border-box",
            "border:3px solid #2563eb",
            "border-radius:8px",
            "background:rgba(37,99,235,0.14)",
            "box-shadow:0 0 0 3px rgba(37,99,235,0.25), 0 6px 20px rgba(15,23,42,0.22)",
            "top:" + Math.round(top) + "px",
            "left:" + Math.round(left) + "px",
            "width:" + Math.round(width) + "px",
            "height:" + Math.round(height) + "px"
        ].join(";");

        const labelText = String(caption || "").trim().slice(0, 96);
        if (labelText) {
            const pill = doc.createElement("div");
            pill.setAttribute("data-waypoint-overlay", "1");
            pill.textContent = "Waypoint · " + labelText;
            const placeBelow = top < 34;
            pill.style.cssText = [
                "position:absolute",
                "left:0",
                placeBelow ? "top:calc(100% + 6px)" : "bottom:calc(100% + 6px)",
                "max-width:320px",
                "white-space:nowrap",
                "overflow:hidden",
                "text-overflow:ellipsis",
                "padding:4px 10px",
                "border-radius:999px",
                "background:#1d4ed8",
                "color:#ffffff",
                "font:600 12px/1.3 system-ui,-apple-system,sans-serif",
                "box-shadow:0 4px 12px rgba(15,23,42,0.28)"
            ].join(";");
            box.appendChild(pill);
        }

        (doc.documentElement || doc.body)?.appendChild(box);
        if (autoClearMs > 0) {
            win.setTimeout(() => {
                if (box.isConnected)
                    box.remove();
            }, autoClearMs);
        }
        return true;
    }

    if (!action) {
        removeOverlay();
        const targets = new Map();
        const controls = [];
        const candidates = [];
        const seen = new Set();
        const extraTexts = [];
        collectFromRoot(document, seen, candidates, extraTexts, 0);

        function priority(element) {
            const rect = element.getBoundingClientRect();
            const onScreen = rect.bottom > 0 && rect.top < innerHeight;
            return (onScreen ? 0 : 2) + (element.matches("a") ? 1 : 0);
        }
        const ordered = candidates.filter(available).map(element => ({ element, priority: priority(element) }))
            .sort((a, b) => a.priority - b.priority);
        for (const { element } of ordered) {
            const control = describe(element, true);
            if (!control)
                continue;
            const id = controls.length + 1;
            targets.set(id, { element, ...control, href: element.href });
            controls.push({ id, ...control });
            if (controls.length >= 90)
                break;
        }
        const id = crypto.randomUUID?.() || Math.random().toString(36);
        globalThis.waypointPageSnapshot = { id, targets, url: location.href };
        const url = new URL(location.href);
        url.username = url.password = url.search = url.hash = "";
        const mainText = document.body?.innerText || "";
        const combinedText = extraTexts.length
            ? (mainText + "\n\n" + extraTexts.join("\n\n")).slice(0, 10500)
            : mainText.slice(0, 10500);
        return { id, url: url.href, text: combinedText, controls };
    }

    const snapshot = globalThis.waypointPageSnapshot;
    if (snapshot?.id !== snapshotId || snapshot.url !== location.href)
        return { error: "The page changed. Start the task again to inspect the new page." };
    if (action.kind === "highlight") {
        const entry = snapshot.targets.get(action.target);
        if (!entry?.element?.isConnected)
            return { done: false };
        return { done: showOverlay(entry.element, action.value || entry.label || "", 0) };
    }
    if (action.kind === "scroll" && ["up", "down"].includes(action.value)) {
        removeOverlay();
        window.scrollBy(0, (action.value === "down" ? 1 : -1) * Math.round(innerHeight * 0.8));
        return { done: true };
    }
    if (action.kind === "press_key" && SAFE_KEYS.has(action.value)) {
        let targetEl = document.activeElement || document.body;
        if (action.target > 0) {
            const entry = snapshot.targets.get(action.target);
            if (!entry?.element?.isConnected)
                return { error: "The proposed control changed. Start the task again to inspect it." };
            targetEl = entry.element;
            const current = describe(targetEl);
            if (!current || current.kind !== entry.kind || current.label !== entry.label ||
                entry.href !== targetEl.href || entry.checked !== current.checked)
                return { error: "The proposed control changed. Start the task again to inspect it." };
            if (action.automatic && current.reviewRequired)
                return { reviewRequired: true };
        }
        if (action.automatic && (!action.target || action.value === "Enter" || action.value === "Space"))
            return { reviewRequired: true };
        if (action.target > 0) {
            showOverlay(targetEl, "Press " + action.value, 900);
            targetEl.focus();
        }
        const keyName = action.value === "Space" ? " " : action.value;
        const opts = { key: keyName, code: action.value, bubbles: true, cancelable: true };
        targetEl.dispatchEvent(new KeyboardEvent("keydown", opts));
        if (action.value === "Enter")
            targetEl.dispatchEvent(new KeyboardEvent("keypress", opts));
        targetEl.dispatchEvent(new KeyboardEvent("keyup", opts));
        if (action.value === "Enter" && targetEl?.form && typeof targetEl.form.requestSubmit === "function") {
            try {
                targetEl.form.requestSubmit();
            } catch {
                // Ignore if form has custom submit handler or validation.
            }
        }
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
        showOverlay(target.element, current.label, 900);
        target.element.click();
    } else if (action.kind === "select" && typeof action.value === "string" &&
        current.selected === target.selected && target.options.some(option => option.value === action.value) &&
        current.options.some(option => option.value === action.value)) {
        showOverlay(target.element, current.label, 900);
        const element = target.element;
        element.value = action.value;
        if (element.value !== action.value)
            return { error: "That option changed before it could be selected." };
        element.dispatchEvent(new Event("input", { bubbles: true }));
        element.dispatchEvent(new Event("change", { bubbles: true }));
    } else if (action.kind === "type" && typeof action.value === "string" && action.value.length <= 500) {
        const win = target.element.ownerDocument?.defaultView || window;
        showOverlay(target.element, current.label, 900);
        target.element.focus();
        if (target.element instanceof win.HTMLInputElement || target.element instanceof win.HTMLTextAreaElement) {
            const prototype = target.element instanceof win.HTMLTextAreaElement
                ? win.HTMLTextAreaElement.prototype : win.HTMLInputElement.prototype;
            Object.getOwnPropertyDescriptor(prototype, "value").set.call(target.element, action.value);
            target.element.dispatchEvent(new Event("input", { bubbles: true }));
            target.element.dispatchEvent(new Event("change", { bubbles: true }));
        } else {
            target.element.textContent = action.value;
            target.element.dispatchEvent(new InputEvent("input", { bubbles: true, data: action.value }));
            target.element.dispatchEvent(new Event("change", { bubbles: true }));
        }
    } else {
        return { error: "This action is unavailable." };
    }
    return { done: true };
}
