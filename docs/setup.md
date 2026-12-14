# Waypoint on Linux

You need a C++17 compiler, CMake, Qt 6.9 or newer with Qt Quick and Qt WebEngine, and the Codex CLI. On Arch and Omarchy the Qt packages are `qt6-base`, `qt6-declarative`, `qt6-svg`, and `qt6-webengine`.

```sh
cd ~/Work/waypoint
bin/build
cmake --install build --prefix ~/.local
codex login status
```

Open **Waypoint** from the app launcher, or run `~/.local/bin/waypoint`. Use `codex login` if you need to sign in with ChatGPT. Waypoint invokes the installed CLI for model requests. The browser has its own profile, so sign into sites inside Waypoint if needed.

Use `waypoint --profile work` for a separate local profile, or `waypoint --private` for an off-the-record browser window. Private sessions keep web cookies and site data in memory and skip local browsing history and session restore. Sending a task still shares the chosen context with Codex.

## Work with the companion

- **Operate** starts a browser task. Describe the outcome in your own words. Waypoint can inspect a live page, propose a click, type into a standard text field, choose a dropdown option, scroll, open a page in a new tab, or switch to an existing tab. Approve a step and the companion inspects the result before proposing the next step. Use **Stop task** to end it.
- **Ask** answers your question. Enable **Include current page in Ask and Research** to send an excerpt of the active page. **Operate** always reads the page it is working on. The task can see tab titles and sanitized URLs, and receives page contents when it inspects that tab.
- **Research** searches for first-party and independent sources in parallel, then combines what they found. It uses live public search. The page checkbox includes page text in the final synthesis if a page is open. It does not hand that page text to the two search workers.
- Use the companion menu to save the current prompt as a workflow. Open it later from **Library → Workflows**, review it, and choose **Run workflow**.
- **Save report** adds the result to **Library → Reports**. Use **Export result to Downloads** in the companion menu for a Markdown file. The library also holds local bookmarks and browsing history.

| Shortcut | Action |
| --- | --- |
| Ctrl+L | Address bar |
| Ctrl+T / Ctrl+W | New or close tab |
| Ctrl+Shift+T | Reopen closed tab |
| Ctrl+Tab | Next tab |
| Ctrl+R | Reload |
| Ctrl+F | Find in page |
| Ctrl+D | Toggle bookmark |
| Ctrl+J | Show or hide companion |
| Ctrl+Shift+S | Split the current and another open tab |

Embedded frames, some custom widgets, and protected inputs may require manual interaction. Browser actions are individually approved and each task has a 12-step limit.

## Verification

Run `bin/test` for the native application tests, including a real Chromium-engine page and a deterministic Codex fixture. It exercises tab navigation, typing, selecting a dropdown option, clicking, observing the resulting change, switching tabs, split view, closed-tab reopening, and parallel research synthesis. The real Codex account was checked separately with a page-context request. An attempt to run the full cross-tab UI scenario against live Codex did not finish within the test session.

The earlier extension prototype and its separate test are retained for development history. The launcher and native workflow use the standalone application.

[Feature matrix](feature-matrix.md)
