# Waypoint

Waypoint is a Chromium side panel that uses a local Codex bridge to answer questions about the current tab and suggest where to go next.

## Run in Chromium

Install Chromium, the Codex CLI, and the Qt 6 build dependencies. Run `codex login status` to confirm that Codex is signed in with ChatGPT.

```sh
bin/build
bin/chromium
```

The launcher uses a dedicated Chromium profile under `$XDG_DATA_HOME/waypoint/chromium` (by default `~/.local/share/waypoint/chromium`). Its tabs, site sign-ins, and history persist in that profile.

Click **Waypoint** in Chromium’s extensions menu to open the side panel. To share the current page with Codex, invoke Waypoint from that tab and enable **Send current page text to Codex**. Chromium grants access to the tab when you invoke the extension. Pinning the extension makes that action available on the toolbar.

The Qt browser remains available as the original prototype.

## How requests work

**Ask Codex** starts a local Codex CLI turn. With a ChatGPT sign-in, that turn uses the account's Codex allowance. Page loads and regular browser controls run locally. Waypoint delegates credential management to the CLI.

Enable **Send page text to Codex** before submitting if the question needs the current page. That sends up to 14,000 characters of rendered body text and the page URL without its query or fragment. With the box clear, it sends only the question.

Codex returns an answer and may propose one HTTP(S) destination. Waypoint displays the destination and opens it when you choose **Open in new tab**. The Chromium panel opens an approved destination in a new tab.

## Development

Run `bin/test` for the backend and offscreen Qt tests. The scaffold's Hyprland theme tests require local Unix sockets. A normal Chromium sandbox is required to exercise the web view.
