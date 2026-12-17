# Waypoint Development Log

This log tracks recent handoffs, verification results, open PR state, and the next concrete tasks so another agent (Codex, Antigravity, or a human contributor) can pick up seamlessly. See `docs/feature-matrix.md` for the full Strawberry parity checklist and `AGENTS.md` for build, test, and coordination rules.

## Current Repository Baseline (2026-12-17)

- **Default branch (`origin/main`)**: `9edb8d2` (includes merged PRs `#1`, `#3` multi-provider CLI, `#4` agentic browser workflows, `#5` showcase agentic UX, and `#6` browser polish & HTML/slides exports).
- **Open stacked feature PRs (all green on GitHub Actions Arch Linux x86-64 Qt 6.12.1 CI and mergeable)**:
  - **PR #7** (`dev/mcp-and-projects`, `5dd0016`, CI run `49994835035`): Opt-in remote HTTP JSON-RPC 2.0 MCP client and workspace projects manager.
  - **PR #8** (`dev/extensions-and-companion-context`, `615c4a7`, CI run `49997807926`): Qt 6.10+ unpacked extension manager (using `WebEngineProfilePrototype` and `loadFinished`/`unloadFinished` signals), companion MCP/project context integration, and `Ctrl+K` indexing.
  - **PR #9** (`dev/showcase-final-polish`, `c8e6860`, CI run `49997807392`): Profile accent colors, one-click failed-run retry, line charts, persistent sorted-safe inline editable tables, and `docs/showcase-demo.md`.
- **Open docs PR**: **PR #2** (`docs/provider-neutral-agent-roadmap`, `e27b840`).
- **Preserved local stash**: `stash@{0}` exists locally — do not drop it.

---

## Handoff Entries

### 2026-12-17 14:56 UTC+2 — Antigravity (Gemini) — ThinkPad desktop polish, default-browser registration, media capture indicators, and tab hover previews
- **Branch**: `dev/thinkpad-polish-and-desktop-parity` (stacked on `dev/agentic-mcp-and-followups` `0d50556`).
- **PR #11 CI confirmed green**: `dev/agentic-mcp-and-followups` (`0d50556`, CI run `50056930983`) passed 11/11 suites on native x86-64 Arch Linux Qt 6.12.1 CI.
- **Files changed**:
  - `share/waypoint.desktop`: Added `%u` argument to `Exec=waypoint %u`, added HTTP/HTTPS/HTML `MimeType=` handlers for Linux default-browser registration, and updated `Comment=Browse with an AI companion`.
  - `src/browsersettings.{h,cpp}`: Added `defaultBrowserStatus()` and `setAsDefaultBrowser()` backed by `xdg-settings` (with timeout guards, private-window protection, and graceful fallback), plus added `"default-browser"` to the `searchSettings()` catalog.
  - `src/SettingsPane.qml`: Added a Default browser section under General (`defaultBrowserSection`, `setDefaultBrowserButton`) showing current desktop default status and allowing one-click Linux registration.
  - `src/BrowserTab.qml`: Added live media capture tracking (`capturingMic`, `capturingCamera`, `capturingScreen`, `capturingMedia`), `markCaptureGranted()`, `stopMediaCapture()`, and per-tab `muted`/`audioMuted` control.
  - `src/Main.qml` and `src/TabStrip.qml`: Wired capture tracking on permission grant, added one-click toolbar capture indicator pill (`stopMediaCaptureButton`), added Mute/Unmute tab option to `tabOptionsMenu`, added inline capture/audio/mute/sleep badges to tabs, and upgraded tab hover tooltips to rich multi-line preview cards via `tabPreviewInfo()`.
  - `src/i18n/en.json`: Synchronized 29 new strings (`1072` total keys, pluralized `Finished · %n page(s)` preserved, `da.json` parity verified).
  - `docs/feature-matrix.md`: Updated tab hover previews, media capture indicators, and Linux default-browser registration entries.
  - `tests/settings_import_tests.cpp` and `tests/waypoint_tests.cpp`: Updated settings catalog count to 17, added `defaultBrowserRegistrationUsesXdgSettingsAndDesktopEntryHandlesHttp()` with fake `xdg-settings`, added live QML capture indicator/stop, tab mute, and hover preview checks, and fixed the deprecated `QDragEnterEvent(QPoint)` compiler warning (zero compiler warnings across the entire build).
- **Build/test status (local `waypoint-build` Docker Arch Linux amd64, Qt 6.12.1)**:
  - `docker exec waypoint-build cmake --build /home/builder/build --parallel 1` — **passed** with zero warnings across all 11 binaries.
  - `docker exec waypoint-build ctest --test-dir /home/builder/build -E '^waypoint_tests$' --output-on-failure` — **passed 10/10** (10.72s).
  - `docker exec -e QT_QPA_PLATFORM=offscreen waypoint-build /home/builder/build/waypoint_tests englishCatalogListsEveryString catalogsMatchTheEnglishOne` — **passed 4/4** (85ms).
  - Native x86-64 GitHub Actions CI for PR #12 queued next.
- **Manual testing still needed (ThinkPad / Linux desktop)**: Interactive desktop testing of `xdg-settings set default-web-browser waypoint.desktop` with installed `waypoint.desktop`, live Google Meet/Zoom mic/camera/screen sharing with audio, real `claude`/`gemini` CLI binaries, real unpacked MV3 Chrome extensions, and Wayland/GPU rendering.
- **Next concrete tasks**:
  1. Confirm PR #12 (`dev/thinkpad-polish-and-desktop-parity`) passes 11/11 suites on GitHub Actions CI.
  2. Next Strawberry parity candidates after PRs #7–#12 merge into `main`: opt-in local stdio command MCP servers (with allowlist/approval and environment sanitization), direct HTTP API provider adapters (OpenAI/Anthropic/Gemini) alongside the CLI runtimes, or tab-between-windows / drag-to-split gestures.

### 2026-12-17 14:43 UTC+2 — Antigravity (Gemini) — Permission-gated agent MCP tool calls, follow-up chips, and showcase E2E tests
- **Branch**: `dev/agentic-mcp-and-followups` (stacked on `dev/showcase-final-polish` + `chore/docker-dev-workflow`).
- **Files changed**:
  - `src/backend.cpp`: Added `mcp_call` to `actionSchema` and documented `browser_state.mcp_tools` + permission-aware `mcp_call` invocation in the `operate_tab` prompt.
  - `src/AgentPane.qml`: Passed enabled, non-blocked `mcpClient.allTools()` in `browser_state.mcp_tools`; implemented permission-gated `mcp_call` handling in `propose()` and `performApprovedStep()` (`allow` auto-runs, `ask` pauses for explicit approval in the step approval card, `block`/unknown/private-window rejects cleanly); fed MCP tool results back into `operateFeedback` and `trace` and resumed the agent loop; added contextual `suggestedFollowups` chips (`followupSuggestionsRow` / `followupChip-*`) below completed run actions (prefilling `prompt` and `workflowMode` without unsolicited runs).
  - `src/i18n/en.json`: Added 19 new UI strings (`1043` total keys, pluralized `Finished · %n page(s)` preserved, `da.json` parity verified).
  - `docs/feature-matrix.md`: Updated MCP custom integrations and recommended follow-up suggestions status.
  - `tests/agentic_workflows_tests.cpp`: Added `STEP_MCP_CALL` backend schema test, `showcaseLenovoStoreDealComparisonPipeline()`, and `showcaseMoodleCalendarDeadlineExtractionPipeline()`.
  - `tests/waypoint_tests.cpp`: Added live QML tests for contextual follow-up chips and live `QTcpServer` JSON-RPC 2.0 `mcp_call` approval, execution, feedback loop, and `block` enforcement.
- **Build/test status (local `waypoint-build` Docker Arch Linux amd64, Qt 6.12.1)**:
  - `docker exec waypoint-build cmake -S /src -B /home/builder/build -G Ninja` — **passed**.
  - `docker exec waypoint-build cmake --build /home/builder/build --parallel 1` (plus incremental `--parallel 2` after fixing two `TaskScratchpad` helper calls in `agentic_workflows_tests.cpp`) — **passed** (all 11 executables built and linked cleanly).
  - `docker exec waypoint-build ctest --test-dir /home/builder/build -E '^waypoint_tests$' --output-on-failure` — **passed 10/10** (10.63s, including `agentic_workflows_tests`, `mcp_projects_tests`, `browser_polish_tests`, `extensions_tests`, `multi_provider_tests`, `waypoint_portal_test`).
  - `docker exec -e QT_QPA_PLATFORM=offscreen waypoint-build /home/builder/build/waypoint_tests englishCatalogListsEveryString catalogsMatchTheEnglishOne` — **passed 4/4** (77ms).
  - Full `windowLoadsAndAnswersTheKeyboard` live WebEngine verification: queued next on native x86-64 GitHub Actions CI.
- **Next concrete tasks**:
  1. Verify full 11/11 native x86-64 GitHub Actions CI green on the new PR for `dev/agentic-mcp-and-followups`.
  2. Next Strawberry parity batch (`dev/browser-polish-phase2`): live mic/camera/screen-share capture indicators on tabs and toolbar, tab hover preview cards, and Linux default-browser `.desktop` registration in Settings.

### 2026-12-17 14:26 UTC+2 — Antigravity (Gemini) — Housekeeping: Docker workflow files & `DEVELOPMENT_LOG.md`
- **Branch**: `chore/docker-dev-workflow` (branched off `origin/main` `9edb8d2`).
- **Commits**:
  - `d9e63a1`: Tracked `AGENTS.md`, `Dockerfile.dev`, and `justfile` for the local Colima/Docker Arch Linux amd64 `waypoint-build` workflow.
  - Current commit: Initialized `DEVELOPMENT_LOG.md` at repository root.
- **Files changed**: `AGENTS.md`, `Dockerfile.dev`, `justfile`, `DEVELOPMENT_LOG.md`.
- **Build/test status**: Verified the local `waypoint-build` Docker container (`colima` + Arch Linux amd64, Qt 6.12.1):
  - `docker exec waypoint-build cmake -S /src -B /home/builder/build -G Ninja` — **passed** (0.9s).
  - `docker exec waypoint-build cmake --build /home/builder/build --parallel 2` — **OOM-killed** (`cc1plus` killed while compiling `tests/waypoint_tests.cpp` alongside a second compiler job under Colima RAM limits); `docker exec waypoint-build cmake --build /home/builder/build --parallel 1` — **passed** (all 24 remaining targets compiled and linked cleanly).
  - `docker exec waypoint-build ctest --test-dir /home/builder/build --output-on-failure` — **8/9 suites passed** (`model_options_tests`, `settings_import_tests`, `privacy_blocker_tests`, `chat_knowledge_tests`, `multi_provider_tests`, `agentic_workflows_tests`, `browser_polish_tests`, `waypoint_portal_test`); `waypoint_tests` passed 30/32 (1 skipped without `poppler`; 2 emulation-timing failures under amd64 emulation at `tests/waypoint_tests.cpp:1040` and `:3243/:3317`, both passing on native x86-64 GitHub Actions CI).
  - Tip for future agents on this Mac: use `--parallel 1` whenever `tests/waypoint_tests.cpp` needs recompilation, and run targeted `ctest -R <suite>` locally for rapid feedback before batching a push for native x86-64 GitHub Actions verification.
- **PR housekeeping completed**: Opened [PR #10](https://github.com/WinnieTheOof/waypoint/pull/10) (`chore/docker-dev-workflow` -> `main`) and retargeted [PR #7](https://github.com/WinnieTheOof/waypoint/pull/7) onto `main` now that PR #6 is merged.
- **Manual testing still needed (ThinkPad / Linux desktop)**: Interactive desktop testing of real `claude` and `gemini` CLI binaries, real unpacked MV3 Chrome extensions, audio/video capture & screen sharing, and GPU/Wayland rendering.
- **Next concrete task**: Start Strawberry feature parity batch on `dev/agentic-mcp-and-followups` (stacked on `dev/showcase-final-polish`): contextual follow-up suggestion chips, permission-gated agent MCP tool invocation (`mcp_call`), and realistic end-to-end showcase tests (mock Lenovo-style store deal comparison + mock Moodle course calendar extraction & `.ics` export).
