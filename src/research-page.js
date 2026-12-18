((selectionOnly, includeLinks) => {
    const page = new URL(location.href);
    page.username = page.password = page.search = page.hash = "";
    const title = document.title.slice(0, 200);
    if (selectionOnly)
        return { title, page: page.href, text: window.getSelection()?.toString().trim().slice(0, 4000) || "" };

    const section = document.querySelector("main, [role=main], #main-content") || document.body;
    if (!section)
        return null;
    const text = section.innerText.slice(0, 13000);
    if (!includeLinks)
        return { title, page: page.href, text };
    const links = [];
    const visited = new Set();
    for (const element of section.querySelectorAll("a[href]")) {
        const label = (element.innerText || element.getAttribute("aria-label") || "").trim().replace(/\s+/g, " ");
        if (!label || !element.getClientRects().length || element.hasAttribute("download"))
            continue;
        let url;
        try {
            url = new URL(element.href);
        } catch {
            // Browsers can expose an unparseable href verbatim.
            continue;
        }
        if (url.origin !== location.origin || url.username || url.password)
            continue;
        if (/(?:^|[\s/_-])(logout|signout|delete|remove|checkout|basket|cart|unsubscribe|kirjaudu|ostoskori)(?:$|[\s/_-])/i
            .test(label + " " + url.pathname))
            continue;
        url.hash = "";
        if (visited.has(url.href) || url.href.length > 2000)
            continue;
        visited.add(url.href);
        const address = url.href;
        url.search = "";
        links.push({ id: links.length + 1, label: label.slice(0, 130), url: address, citation: url.href });
        if (links.length >= 70)
            break;
    }
    return { title, page: page.href, text, links };
})
