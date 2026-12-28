# Waypoint Agent Roadmap

*Last updated: 2026-12-27 · Unified cross-platform repository (`WinnieTheOof/waypoint`: Linux shipping target + Apple silicon macOS preview)*

This roadmap is the concise pickup index for coding agents working on Waypoint. For full Strawberry parity details see [feature-matrix.md](feature-matrix.md), for build/coordination rules see [../AGENTS.md](../AGENTS.md), and for recent verification handoffs see [../DEVELOPMENT_LOG.md](../DEVELOPMENT_LOG.md).

## Current Baseline

| Target | Branch | Head | Status |
| --- | --- | --- | --- |
| **Unified integration branch (Linux + macOS)** | `dev/browser-usability-fixes` | `92f88a3` | `dev/browser-usability-fixes`, `dev/macos-preview`, and `dev/team-memory-contract` are now unified into one codebase (pending final verification & merge to `main`). Includes core browser, multi-provider CLI, Operate sessions (#15), completion summaries (#16), per-task Operate controls (#18), delegation approval fix (#19), guided onboarding (#20), Issue #17 Phase 1 contract/ACL harness, Mac Dec 21–26 parity sync, Mac browser import roots + System Settings guidance, and Mac native URL/appearance/locale/Finder CLI discovery. |
| **Default branch (`main`)** | `origin/main` | `da7c1b1` (2026-12-18) | Stale relative to `dev/browser-usability-fixes`. Open Issue #19 CI failure reproduces here; #16, #18, #20, #17 Phase 1, and the unified macOS layer are implemented on `dev/browser-usability-fixes` and pending final verification & merge to `main` with owner approval. |

**Safety boundaries:** Never merge to `main`, force-push, or drop `stash@{0}` without owner approval. Push only when authorized.

## Open GitHub Issues Summary (`WinnieTheOof/waypoint`)

| Issue | Scope | State (2026-12-27) | Next Action |
| --- | --- | --- | --- |
| **#20** | Guided onboarding ("Get to know me" starter profile) | **Implemented** on `dev/browser-usability-fixes` (`28079dc`) | Merge to `main` with unified branch. |
| **#19** | Failing Linux CI approval-state test on `main` | Fixed on dev (`b2bb6cc`, `f2f9589`) | Merge dev fixes into `main` when owner approves. |
| **#18** | Almost-autonomous Operate mode with risk-based approvals | **Implemented** on unified branch (`d428455`, synced to Mac) | Run manual case 3 on desktop. |
| **#17** | Permissioned team memory from meeting insights | [Phase 1 harness](team-memory-contract.md) merged (`30e7a95`) | Verify production identity and policy integration before UI publication. |
| **#16** | Operate completion summary note in companion | **Implemented** on unified branch (`b4e9c93`, synced to Mac) | Live wording check later. |
| **#15** | Persistent `stream-json` Operate sessions (all 4 CLIs) | **Implemented** on unified branch | Run live Linux timing; debug Claude Code `liveOperateForm` timeout on Mac with owner. |
| **#14** | Native macOS port | **Unified** onto `dev/browser-usability-fixes` (`92f88a3`) | Complete remaining [macos-roadmap.md](macos-roadmap.md) §2–§4 items and interactive checks. |

## Prioritized Agent Task Queue

Pick tasks in priority order, match the model tier to task complexity per [../AGENTS.md](../AGENTS.md) (`Hydrogen` for routine/doc/test work, `Neon Medium` for ordinary implementation, `Neon High`/`Carbon` only for security/architecture or hard debugging), and use isolated worktrees when editing concurrently.

### Recently Completed on Unified Branch (`dev/browser-usability-fixes`)

- **Issue #20: Guided onboarding ("Get to know me")** (`28079dc`) — Provider-neutral flow, **Personalize Waypoint** / **Skip for now**, **Get to know me** entry, editable **Your starter profile** preview, memory merge/diff, and synthetic provider tests.
- **macOS Parity Sync (Dec 21–26 shared features)** (`7907e1b` / `92f88a3`) — Ported routine examples, proactive agents, transcript search, 7-day routine calendar, local `.ics` calendar, compact replies, `Ctrl/Cmd+K` search, floating dashboard, #18, #16, #19, and Dec 26 stability fixes.
- **macOS Browser Imports & System Settings Guidance** (`075258c`) — Mac profile discovery roots, Safari HTML bookmark import, and macOS System Settings default-browser guidance.
- **macOS Native Links, Appearance, Locale & Finder CLI Discovery** (`a6c60ac`) — `CFBundleURLTypes` (`http`/`https`), `QFileOpenEvent` queuing, native appearance/locale in `theme.cpp`/`translator.cpp`, and shared Finder-safe CLI discovery.
- **Issue #17 Phase 1 (Contract & ACL Harness)** (`e8febc8`, merged `30e7a95`) — [team-memory-contract.md](team-memory-contract.md), reference server, ACL fixtures, `team_memory_tests`, and `team_memory_contract_tests` registered in CTest/CI.
- **Direct HTTP API Provider Adapters** (`feat/wave2-integration`) — Opt-in OpenAI-compatible (including local loopback Ollama/LM Studio), Anthropic Messages, and Gemini REST adapters with `0600` key storage, header-only auth, error redaction, and loopback mock server tests.
- **Confirmed Local Command (stdio) MCP, Site Storage Clearing & Remote Filter Subscriptions** (`feat/wave2-integration`) — Opt-in stdio MCP servers with explicit confirmation and sanitized env, `Local Storage`/`IndexedDB`/`Service Worker`/`Session Storage` clearing, and safe HTTPS/loopback manual EasyList subscriptions.
- **Address Bar Polish, Private-Window Library Isolation, Sidebar Customization & Built-in Help** (`2fe5a69`) — Non-floating address placeholder + unfocused URL start-position reset, private-window `Workspace` read/write isolation, per-profile hidden sidebar toggles, and offline `waypoint://help`.
- **In-Browser Agentic Speedups** (`58f0836`) — Permission-checked batched `next_actions` (up to 4 steps/turn), warm multi-turn HTTP API Operate sessions + Anthropic prompt caching, snapshot delta compression on reused warm turns, pre-warmed CLI Operate handshakes, zero redundant `save_item` worker re-inspections, adaptive 60 ms in-page settle, and cached `getBoundingClientRect()` in `page-agent.js`.
- **Native macOS Menu Bar, Drag-to-Split & Move Tab to New Window** (`58f0836`) — Native AppKit `NSMenu` bar (`src/mac/menubar.{h,mm}`), drag-to-split drop target, and context-menu tab-to-new-window launcher.
- **Tab/Reading-List Import & Extension Surface Metadata** (`58f0836`) — OneTab/Firefox/JSON/HTML tab list importer and MV2/MV3 popup/side-panel/options/commands metadata with path-traversal guards.
- **Read-Only OAuth 2.0 PKCE Account Connector Framework** (`feat/wave4-integration`) — [connected-accounts.md](connected-accounts.md), `src/oauthconnector.{h,cpp}` with `0600` token storage, revision deduplication, disconnect/revocation cleanup, and `oauth_connector_tests` in CTest/CI.
- **Issue #17 Phase 2: Team Memory Private Draft Review & Retrieval UI** (`feat/wave4-integration`) — `TeamMemoryController`, `TeamMemoryPane.qml` (`waypoint://team-memory`), "Draft team insight…" from `MeetingsPane.qml`, strict separation from local profile memory, and auto-publish strictly off.

### P2 — Next Architecture & Feature Wave

1. **Remaining Single-Device Parity Items** (shared, pick independently):
   - Wire `OAuthConnector` UI and register live Google/Microsoft read-only client IDs with test accounts — *Tier: Neon Medium*.
   - Password/passkey credential workflow and cookie/password import — *Tier: Neon Medium*.
   - Chrome Web Store one-click install and embedded extension popup/side-panel views — *Tier: Neon Medium*.
   - Issue #17 Phase 3: connect `TeamMemoryController` to a real hosted authenticated team service — *Tier: Neon High / Carbon*.
   - ScreenCaptureKit system-audio capture and Developer ID signing/notarized DMG (#14) — *Tier: Owner / Hardware-gated*.

### P3 — Owner & Hardware-Gated Verification (Do Not Fabricate)

- **ThinkPad native Linux (`docs/manual-tests.md` cases 8–17):** Screen sharing with audio, fractional scaling, Wayland/X11 portal pickers, floating dashboard window stacking, keyboard focus, live microphone capture, and live Linux Operate timing (#15).
- **Apple Silicon Mac interactive & distribution (`docs/mac-checks.md`, `docs/macos-roadmap.md` §3–§4):** Finder launch, native file panels, microphone consent, ScreenCaptureKit system-audio spike, Claude Code `liveOperateForm` timeout investigation (#15), Developer ID signing + notarized DMG on a clean second Mac.
- **Deferred:** Cross-device sync (Checkpoint 7), Intel Mac support, and dedicated security review.

## Verification Commands

- **Linux (primary checkout `<repo>` via Docker `waypoint-build`):**
  ```sh
  docker exec waypoint-build cmake -S /src -B /home/builder/build -G Ninja
  docker exec waypoint-build cmake --build /home/builder/build --parallel 1
  docker exec waypoint-build ctest --test-dir /home/builder/build --output-on-failure
  ```
- **macOS (unified checkout `<repo>` or worktree via native arm64 Qt 6.11.3):**
  ```sh
  cmake -S <repo> -B <repo>/build/macos -G Ninja -DCMAKE_PREFIX_PATH=<repo>/build/mac-tools/6.11.3/macos
  cmake --build <repo>/build/macos --parallel 4
  QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Material ctest --test-dir <repo>/build/macos --output-on-failure -E '^waypoint_portal_test$'
  ```
