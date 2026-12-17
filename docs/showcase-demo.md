# Waypoint Showcase Demo Guide

This runbook walks through building Waypoint on x86-64 Linux and demonstrating its multi-provider CLI runtime, live agentic browser workflows, and Strawberry 1.1 parity capabilities end to end.

## 1. Build and Install on x86-64 Linux

Ensure Qt 6.9+ (Qt 6.10+ recommended for live `QWebEngineExtensionManager` support) and Qt WebEngine are installed, along with at least one authenticated AI CLI (`codex`, `claude`, or `gemini`):

```bash
bin/build
dbus-run-session -- bin/test
cmake --install build --prefix ~/.local
```

Verify your chosen CLI is signed in before starting the demo:

- OpenAI Codex: `codex login status`
- Anthropic Claude Code: `claude --version` (signed in via `claude`)
- Google Gemini CLI: `gemini --version` (signed in via `gemini`)

## 2. Five-Minute Showcase Flow

1. **First-Run Multi-Provider Onboarding (`waypoint://settings/providers`)**:
   - Launch Waypoint with a fresh showcase profile (`waypoint --profile showcase`).
   - Show the first-run provider picker detecting installed CLIs (`OpenAI Codex`, `Claude Code`, `Gemini CLI`), selecting one without API keys leaking across providers, and switching model/effort in the companion toolbar.
   - Optionally open `waypoint://settings` to pick a **Profile accent color** (for example, Ocean or Emerald) so the showcase profile has a crisp top accent bar.

2. **Live Agentic Shopping Workflow (Lenovo Education Store)**:
   - Open the Lenovo Education Store (or any storefront) in the active tab.
   - In the empty companion pane, click the **Compare store deals** Quick Workflow playbook, customize specs (e.g., 32 GB RAM, under 1500 EUR), and click **Run workflow**.
   - Highlight three live moments for the audience:
     - **Visual step highlighting**: Waypoint draws a live blue focus ring and `Waypoint · <action>` badge directly over the target filter, input, or button before acting.
     - **Safe login handoff (`manual_step`)**: When the store asks for education sign-in or 2FA, Waypoint pauses with **"Your turn in the browser"** so you log in yourself without sharing passwords, then click **Continue**.
     - **Structured scratchpad, sortable table, charts, and Slide Deck export**: As Waypoint calls `save_item` across pages, items populate **Collected items**, finish in a sortable unit-aware comparison table (click **Price** to sort, switch **Chart** between **Bar** and **Line**, or live-edit a cell with a coupon discount), and export in one click via **Export slides** into a keyboard-navigable HTML deck.

3. **Cross-Site Academic Workflow (Moodle to Google Calendar)**:
   - Open your Moodle calendar/dashboard and click **Sync deadlines to Calendar** from Quick Workflows.
   - Pause for university SSO login if needed, let Waypoint extract upcoming exams and assignments (including inside same-origin iframes) into **Collected items**, then click **Export .ics** to generate an RFC 5545 calendar file or **Add to Calendar** to open a pre-filled Google Calendar event tab.

4. **Workspace Power Features (`Ctrl+K`, Projects, MCP, Extensions, Resilience)**:
   - Press `Ctrl+K` to show Universal Search jumping instantly across open tabs, chats, saved projects (`waypoint://projects`), remote HTTP MCP integrations (`waypoint://settings/mcp`), unpacked Chromium extensions (`waypoint://settings/extensions`), privacy/ad-blocker controls (`waypoint://settings/privacy`), and idle tab suspension settings (`waypoint://settings`).
   - In `AgentPane`, show attaching a saved Project or running a reviewed MCP tool directly into companion context.

## 3. Live Demo Fallback Tips

- If a CLI provider hits a transient network drop or rate limit during the demo, click the one-click **Retry** button beside the companion status line, or switch to another signed-in CLI provider in the model picker (with explicit cross-provider confirmation).
- Keep a pre-saved Project and saved comparison Report in your showcase profile so you can demonstrate sortable charts, HTML/Slide Deck export, and `Ctrl+K` search even offline.
