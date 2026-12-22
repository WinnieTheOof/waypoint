# Waypoint

Waypoint is a Linux browser built with Qt Quick and Qt WebEngine. Group and pin tabs, compare pages side by side, and keep work and personal browsing in separate profiles.

macOS support is [planned](docs/macos-roadmap.md). Linux is the current supported platform.

An optional AI companion can answer questions about a page, compare sources across tabs, and propose browser actions. It uses a command-line provider you sign into locally. Waypoint supports OpenAI Codex, Claude Code, Gemini CLI, and Google Antigravity CLI.

## Run on Linux

With a C++17 compiler, CMake, and Qt 6.9 or newer installed, run these commands from the repository root.

```sh
bin/build
./build/waypoint
```

See [Linux setup](docs/setup.md) for packages, desktop installation, and provider selection. Choose **Browse without AI** to skip setup for this profile. To switch later, click the provider name below **Companion** or open **Settings → Switch AI provider**.

## Try it

- Press **Ctrl+L** to search or enter a URL. Open a second page and press **Ctrl+Shift+S** to compare both tabs.
- Press **Ctrl+F** to find text. Use **Enter** and **Shift+Enter** to move between matches.
- Press **Ctrl+J** to toggle the companion. Choose **Ask** for a question, **Research** for public sources, or **Operate** for a browser task.
- Press **Ctrl+K** to find tabs, chats, meeting notes, tasks and agents. Open a new tab to check ongoing work and recent results.
- Choose [**Float dashboard**](docs/setup.md#floating-dashboard) from the companion **⋯** menu to keep recording controls, tasks and agent activity in view while browsing.
- Under **Meetings → Upcoming**, [link a local calendar](docs/setup.md#upcoming-meetings). Use **Routines → New agent** to [suggest research](docs/setup.md#set-up-a-proactive-agent) when a meeting or task matches a phrase.

In regular windows the companion includes visible page excerpts by default when you send a request. Review the context selection and browser permissions before starting a task. Private windows start with visible page sharing off.

[Setup and shortcuts](docs/setup.md) · [Manual tests](docs/manual-tests.md) · [Feature status](docs/feature-matrix.md) · [MIT license](LICENSE)
