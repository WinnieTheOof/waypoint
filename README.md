# Waypoint

Waypoint is a cross-platform browser built with Qt Quick and Qt WebEngine. Group and pin tabs, compare pages side by side, and keep work and personal browsing in separate profiles.

Linux is the primary shipping target, and an [Apple silicon macOS preview](docs/macos-roadmap.md) lives in the same repository. See the [Mac hands-on checklist](docs/mac-checks.md).

An optional AI companion can answer questions about a page, compare sources across tabs, and propose browser actions. It uses a command-line provider you sign into locally. Waypoint supports OpenAI Codex, Claude Code, Gemini CLI, and Google Antigravity CLI.

## Run on Linux

With a C++17 compiler, CMake, and Qt 6.9 or newer installed, run these commands from the repository root.

```sh
bin/build
./build/waypoint
```

See [Linux setup](docs/setup.md) for packages, desktop installation, and provider selection, and [macOS roadmap](docs/macos-roadmap.md) for the Apple silicon preview build. Choose **Browse without AI** to skip setup for this profile. To switch later, click the provider name below **Companion** or open **Settings → Switch AI provider**.

## Workspace

Open a new tab to search the web, reopen a recent page, read meeting notes or continue a saved report. Select **Dashboard** above the companion chat for a compact meeting panel. Starting a recording expands it automatically. You can change tabs, pause, resume or stop and save without leaving the page. Select the meeting title for details. Private windows keep both dashboards hidden.

## Try it

- Press **Ctrl+L** to search or enter a URL. Open a second page and press **Ctrl+Shift+S** to compare both tabs.
- Press **Ctrl+F** to find text. Use **Enter** and **Shift+Enter** to move between matches.
- Press **Ctrl+J** to toggle the companion. Choose **Ask** for a question, **Research** for public sources, or **Operate** for a browser task.
- Press **Ctrl+K** to find tabs, chats, meeting notes, tasks and agents. Open a new tab to check ongoing work and recent results.
- After provider setup, choose **Personalize Waypoint** (or open **Get to know me** in Skills and Memory) for guided onboarding and an editable starter profile.
- Choose [**Float dashboard**](docs/setup.md#floating-dashboard) from the companion **⋯** menu to keep recording controls, tasks and agent activity in view while browsing.
- Under **Meetings → Upcoming**, [link a local calendar](docs/setup.md#upcoming-meetings). Use **Routines → New agent** to [suggest research](docs/setup.md#set-up-a-proactive-agent) when a meeting or task matches a phrase.

In regular windows the companion includes visible page excerpts by default when you send a request. Review the context selection and browser permissions before starting a task. Private windows start with visible page sharing off.

[Setup and shortcuts](docs/setup.md) · [Manual tests](docs/manual-tests.md) · [Feature status](docs/feature-matrix.md) · [MIT license](LICENSE)
