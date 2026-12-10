# Run and verify Waypoint on Linux

Install Chromium, the Codex CLI, Python 3, CMake, a C++17 compiler, and Qt 6 Base, Declarative, SVG and WebEngine development packages. On Arch/Omarchy the Qt packages are `qt6-base`, `qt6-declarative`, `qt6-svg` and `qt6-webengine`. Node.js is needed only for the panel test.

```sh
cd ~/Work/waypoint
codex login status
bin/build
bin/chromium
```

If Codex is signed out, run `codex login` and complete the ChatGPT sign-in. Waypoint invokes the installed CLI and uses its account. The dedicated Waypoint Chromium profile keeps browsing history and site sign-ins under `$XDG_DATA_HOME/waypoint/chromium`, or `~/.local/share/waypoint/chromium` by default.

1. Open a web page and click **Waypoint** in Chromium’s extensions menu. Pin it to use the toolbar. **Include current tab** is on by default and captures fresh page text when you click **Ask Codex**. After switching tabs or navigating to another site, click the toolbar icon again if Chromium requires a fresh grant. Turn off the checkbox to ask without the current page. If Waypoint cannot read the page, choose **Allow** for that site. If the panel first offers **Identify current site**, accept the tab-details prompt, then choose **Allow**. **Send without this tab** sends the same draft with any other attached sources. Press **Enter** to send or **Shift+Enter** for a new line.
2. Open **Sources and instructions** and choose **Choose from open tabs** for other pages. Chromium asks for tab-list access, then prompts for access to the selected site as needed. **Keep a snapshot of this tab** preserves a page as context even after you switch away. You can also attach a text file or save instructions.
3. Ask the companion to compare sources. The request sends your question, bounded excerpts of the current tab and attached sources, saved instructions, and up to six recent conversation entries to Codex. Page excerpts omit the URL query and fragment. Sources stay in the open panel, and the transcript and instructions are stored in the dedicated profile.
4. Ask a follow-up, review any proposed URL, and choose **Open in new tab** to visit it. Choose **Export** for a Markdown transcript. **New chat** clears the saved transcript and attached sources after confirmation.

## Verification

```sh
bin/build
node tests/chromium_workflow.mjs
QT_QPA_PLATFORM=offscreen build/waypoint_tests \
  validatesWebAddresses sendsPageContextAndValidatesProposal windowLoadsAndAnswersTheKeyboard
```

The panel workflow test executes the extension JavaScript and the real native host and C++ subprocess bridge on Linux, using simulated Chromium APIs and a deterministic Codex executable. It covers two sources, saved instructions, follow-up context, explicit new-tab approval, rejection of a file URL, export and transcript clearing.

On December 10, 2026 the full Qt suite and simulated panel workflow passed. A separate headless Chromium smoke test captured a local HTTP fixture using the panel, sent it through the real native host and signed-in Codex CLI, and displayed the expected answer in the transcript. The isolated test extension used an explicit localhost grant. The regular Waypoint profile still uses the toolbar's temporary tab grant, whose interactive flow was not exercised in that smoke test. Chromium also opened the regular Waypoint profile and loaded its extension with the matching native-host registration.

See [the feature matrix](feature-matrix.md) for inherited browser features, dependencies and implementation status.
