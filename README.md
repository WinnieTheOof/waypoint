# Waypoint

![Waypoint with the companion open](docs/waypoint.png)

Waypoint is an early Linux browser with a Codex companion. Use it to answer questions about the current page or get a suggested destination. Each request is independent.

## Run locally

Build with CMake, a C++17 compiler, Qt 6 Declarative, and Qt 6 WebEngine. Install the Codex CLI and sign in with ChatGPT using `codex login`. Confirm the account with `codex login status`.

```sh
bin/build
cmake --install build --prefix ~/.local
```

Open Waypoint from the launcher. Press **Ctrl+L** to enter a web address, **Ctrl+R** to reload, or **Ctrl+J** to show or hide the companion.

## How requests work

**Ask Codex** starts a local Codex CLI turn. With a ChatGPT sign-in, that turn uses the account's Codex allowance. Page loads and regular browser controls run locally. Waypoint delegates credential management to the CLI.

Enable **Send page text to Codex** before submitting if the question needs the current page. That sends up to 14,000 characters of rendered body text and the page URL without its query or fragment. With the box clear, it sends only the question. The browser uses a temporary profile, so site sign-ins and browsing history are cleared at exit.

Codex returns an answer and may propose one HTTP(S) destination. Waypoint displays the destination and opens it when you choose **Open suggested page**. This first version supports one browsing view and one proposed navigation per request.

## Development

Run `bin/test` for the backend and offscreen Qt tests. The scaffold's Hyprland theme tests require local Unix sockets. A normal Chromium sandbox is required to exercise the web view.
