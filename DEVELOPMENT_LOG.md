# Waypoint Development Log

This log tracks recent handoffs, verification results, open PR state, and the next concrete tasks so another agent (Codex, Antigravity, or a human contributor) can pick up seamlessly. See `docs/feature-matrix.md` for the full Strawberry parity checklist and `AGENTS.md` for build, test, and coordination rules.

## Current Repository Baseline (2026-12-18)

- **Default branch (`origin/main`)**: `da7c1b1` (includes PR #13 and the delegated worker update).
- **Open docs PR**: **PR #2** (`docs/provider-neutral-agent-roadmap`, `e27b840`, superseded by PR #3).
- **Preserved local stash**: `stash@{0}` exists locally — do not drop it.

---

## Handoff Entries

### 2026-12-21 · Codex · Shared workspace on `dev/browser-usability-fixes`

- After the initial push, `docker exec waypoint-build mkdir -p /home/builder/build/workspace-review && docker exec waypoint-build env WAYPOINT_TEST_UI_DIR=/home/builder/build/workspace-review QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Material /home/builder/build/waypoint_tests windowLoadsAndAnswersTheKeyboard` passed but the 1,280 px capture showed a missing button background. `bdd33d4` pairs the dashboard action's text and fill explicitly. `docker exec waypoint-build cmake --build /home/builder/build --parallel 1 && docker exec waypoint-build env WAYPOINT_TEST_UI_DIR=/home/builder/build/workspace-review QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Material ctest --test-dir /home/builder/build --output-on-failure` passed 11/11 suites in 96.73 seconds including the rendered fill check and Web mode assertions. Inspected both 720 and 1,280 px captures with synthetic data.
- `37252d6` ports the sidebar, Chat/Web draft, meeting search, starter skills and compact layout from the [Strawberry walkthrough](docs/workspace-comparison.md). Kept Linux provider switching, queue checks, crash recovery and audio device selection. `da323bb` adds the opt-in synthetic Operate test. No live providers were requested during this port.
- Configured with `docker exec waypoint-build cmake -S /src -B /home/builder/build -G Ninja`. GCC ran out of memory compiling the large window test on the 2 GB builder at both `docker exec waypoint-build cmake --build /home/builder/build --parallel 2` and `docker exec waypoint-build cmake --build /home/builder/build --parallel 1`. After `d95bcf7`, repeated configuration and the serial build passed. Only `tests/waypoint_tests.cpp` uses `-O0` for GCC Release. The app and core retain `-O3`.
- `docker exec waypoint-build ctest --test-dir /home/builder/build --output-on-failure` passed 11/11 suites in 100.52 seconds, including the offscreen window test. The PDF test skipped because Poppler was unavailable. Five live provider checks remained off. The container could not initialize an OpenGL context.
- Next, check the drawer, keyboard focus and fractional scaling on a Linux desktop using the [launch instructions](docs/workspace-comparison.md#try-it-on-linux).

### 2026-12-20 — Codex — Visible page sharing on `dev/browser-usability-fixes`

- `e76831c` adds `PageContextControl.qml` and updates `Main.qml` and `AgentPane.qml`. Split pages have separate titles. Clearing the selection drops tab identity, address and excerpts from new requests, including Delegate. Explicit Operate still has an active target. Queued and attached sources keep their own context.
- Passed `docker exec waypoint-build cmake --build /home/builder/build --parallel 1` and `docker exec waypoint-build ctest --test-dir /home/builder/build` (11/11, 93.51 s). The window fixture exercised split titles, removing pages, draft metadata in five modes and the request to a simulated provider. No routine dialog binding warnings. Poppler extraction and live Antigravity skipped. Passed `build/mac-tools/6.11.3/macos/bin/qmllint src/PageContextControl.qml` and inspected the 342 px sample with `QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Material build/mac-tools/6.11.3/macos/bin/qml build/PagePreviewFixture.qml`.
- Next check keyboard navigation and title updates in a real split on the ThinkPad. Live AI and security review remain deferred.

### 2026-12-20 — Codex — Research history and provider consistency on `dev/browser-usability-fixes`

- Verified GitHub received `97268b5` and the private Mac checkpoint `4f87001`. `5211178` pins provider and model through synthesis, preserves companion attribution in chats and journal entries, and records interruptions without replaying completed occurrences. `RoutinesPane.qml` filters history by ID and searches companion names. `RoutineScheduler` restores the previous schedule on failed writes.
- Passed `docker exec waypoint-build cmake --build /home/builder/build --parallel 1 --target waypoint_core`, `docker exec waypoint-build cmake --build /home/builder/build --parallel 1 --target waypoint_tests`, `docker exec waypoint-build env QT_QPA_PLATFORM=offscreen /home/builder/build/waypoint_tests scheduledResearchSavesOneReportAndRestoresState`, then `docker exec waypoint-build cmake --build /home/builder/build --parallel 1` and `docker exec waypoint-build ctest --test-dir /home/builder/build` (11/11, 93.77 s). Fixed a dialog-close binding loop in the log. `docker exec waypoint-build env QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software /home/builder/build/browser_polish_tests routineSearchAndStatusCombine interruptedRoutinesReconcileTheirOwnJournalEntries` passed without warnings. Inspected sample runs with `QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Material build/mac-tools/6.11.3/macos/bin/qml build/HistoryFixture.qml`.
- Next verify history navigation, same-name routines and archived chats on a desktop. The next full build will include the corrected dialog. Live checks remain deferred.

### 2026-12-20 — Codex — Reuse Operate sessions on `dev/browser-usability-fixes`

- `2bfa073` extends [#15](https://github.com/WinnieTheOof/waypoint/issues/15) to Antigravity, Claude, Codex and Gemini. `OperateSession`, `Backend`, `AgentPane.qml` and `BrowseWorker.qml` scope processes to individual tasks. Private windows keep one-shot requests. The provider dialog offers a per-profile opt-in for Codex versions that cannot ignore local configuration. [Protocol and timing notes](docs/operate-sessions.md).
- `docker exec waypoint-build cmake --build /home/builder/build --parallel 1` and `docker exec waypoint-build ctest --test-dir /home/builder/build` passed 11/11 initially and after the timing and configuration changes (94.14 s). A process teardown warning prompted a final rebuild and rerun. All 11 suites passed in 93.36 s without the warning. Poppler extraction and live Antigravity were skipped. `docker exec waypoint-build env WAYPOINT_SESSION_TIMING=1 /home/builder/build/multi_provider_tests persistentOperate idleOperateProcessExpiresBetweenApprovals legacyCodexFallsBackOnlyBeforeDispatch` passed with simulated CLIs. One process handled three turns for each provider. Tested cancellation, crash without replay, idle expiry, handshake fallback and settings reset.
- The Mac preview run exposed a race in the cancellation fixture. The test now waits for prompt receipt as well as process startup. `docker exec waypoint-build cmake --build /home/builder/build --parallel 1 --target multi_provider_tests` and `docker exec waypoint-build ctest --test-dir /home/builder/build -R '^multi_provider_tests$' --output-on-failure` passed on Linux after that test-only change.
- Inspected the dialog with `QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Material build/mac-tools/6.11.3/macos/bin/qml build/ProviderWarmFixture.qml` and verified cancel, switching providers, confirmation and private visibility with `QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Material build/mac-tools/6.11.3/macos/bin/qml build/ProviderWarmChecks.qml` using local fixtures. Next, when the owner is ready, run the timing comparison on a desktop. No live requests, latency or cache claims, or security review.

### 2026-12-19 — Codex — Context selection and routine editing on `dev/browser-usability-fixes`

- Pushed the earlier Linux checkpoint `374483c` to `origin/dev/browser-usability-fixes`. `f6e20d4` adds four section controls, balanced preview lengths and a one-message saved-memory override in `WorkspaceContext`, `Main.qml` and `AgentPane.qml`. Queued source metadata survives persistence. `RoutinesPane.qml` and `RoutineScheduler` now edit schedules in place and preserve paused and unscheduled states.
- `docker exec waypoint-build cmake --build /home/builder/build --parallel 1` and `docker exec waypoint-build ctest --test-dir /home/builder/build` initially passed 10/11 suites. A completed-routine edit test ran against an older scheduler build. `docker exec waypoint-build cmake --build /home/builder/build --parallel 1 --target browser_polish_tests` and `docker exec waypoint-build ctest --test-dir /home/builder/build -R '^browser_polish_tests$' --output-on-failure` passed. The repeated full build and test commands passed 11/11 suites in 79.73 s including the simulated request fixture. PDF extraction requires Poppler. Live Antigravity stayed off.
- Inspected offscreen context and routine fixtures with `QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Material build/mac-tools/6.11.3/macos/bin/qml`. Next run [manual case 11](docs/manual-tests.md) on the ThinkPad and add per-routine history. No live AI or security review.

### 2026-12-19 — Codex — Workspace context on `dev/browser-usability-fixes`

- `eb3f171` adds `WorkspaceContext`, a generated profile Markdown file, preview and explicit chat attachment. The dashboard lists pinned and recent chats. `RoutinesPane.qml` searches names and questions and filters by status. See [the comparison and roadmap](docs/workspace-roadmap.md).
- Ran `docker exec waypoint-build cmake --build /home/builder/build --parallel 1` and `docker exec waypoint-build ctest --test-dir /home/builder/build`. First pass 9/11 with a shortcut during dialog teardown and a file ownership test built ahead of its implementation. Waited for dialog teardown and rebuilt. All 11 suites passed in 79.30 s. After a dropdown sizing fix and a notice for stale attachments the same commands passed 11/11 again in 78.98 s. Poppler extraction and opt-in live Antigravity skipped. With `QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Material build/mac-tools/6.11.3/macos/bin/qml`, inspected local fixtures for the 320 and 840 px dashboards, a 720 × 500 context dialog and 430 px routines pane.
- Next check profile switching, Markdown updates, attachments and chat focus on the ThinkPad. Then add selection of context sections. No live AI, real recording, security review or push.

### 2026-12-19 — Codex — Dashboard follow-ups on `dev/browser-usability-fixes`

- `d2a9def` brings the new-tab dashboard and companion recording panel to Linux. `baeb235` uses local whisper.cpp after saving a recording if a model is configured. `Meetings` extracts short decision and discussion excerpts and up to eight suggested tasks. `FollowUpPanel.qml` adds personal tasks, source links, completion and dismissal. Manual provider notes remain separate.
- `docker exec waypoint-build cmake --build /home/builder/build --parallel 1` and `docker exec waypoint-build env WAYPOINT_DASHBOARD_SCREENSHOT=/home/builder/build/dashboard-tasks.png ctest --test-dir /home/builder/build` ran with synthetic audio and fake tools. First run passed meeting checks, then timed out in the independent worker handoff (10/11 suites). Added a page-title check before resuming the worker and separate Finnish and Swedish tests. The repeat build and test commands passed 11/11 suites in 79.82 s. PDF extraction skipped for missing Poppler and the live Antigravity test stayed off. Inspected the Linux dashboard capture and 320 px and 840 px local Qt fixtures.
- Next run case 7 in [manual tests](docs/manual-tests.md) with a real speech model and consented recording. No microphone, live AI requests or security review during development. Tasks are part of meeting data for profile resets.

### 2026-12-19 — Codex — Linux session recovery on `dev/browser-usability-fixes`

- `47a887c` checkpoints regular tab and split selection in `Workspace`, records interrupted sessions and offers selective restore before loading saved tabs. Private and worker tabs stay out. `BrowserTab.qml` clears capture state on renderer exit. `AgentPane.qml` keeps the queued Edit control in view after footer resizing. The integration test checks the pointer target before clicking.
- `docker exec waypoint-build cmake --build /home/builder/build --parallel 1` and `docker exec waypoint-build ctest --test-dir /home/builder/build` passed 11/11 suites in 75.68 s including provider search, switching, draft and queue handling, selective restore and simulated renderer exits. A child process exited without cleanup after saving tabs. A new workspace recovered the checkpoint. PDF extraction skipped because Poppler is absent. Live Antigravity was left off. A repeat with `docker exec waypoint-build ctest --test-dir /home/builder/build -R '^(waypoint_tests|browser_polish_tests)$'` passed 2/2 in 61.94 s.
- Next run Linux desktop cases 1 and 10 in [manual tests](docs/manual-tests.md), including a force quit of a disposable profile. Recovery saves web addresses and tab layout, excluding page state and unsent form input. These changes are local to the Linux branch. Live provider and security review work remains deferred.

### 2026-12-19 — Codex — Linux provider switching on `dev/browser-usability-fixes`

- `63c1770` adds a provider switch under the companion name, a Settings link, and Ctrl+K search. Adapted the shared provider setup from `59d9937` without bringing over the Mac build or dashboard. Active requests keep their provider, and queued messages in existing chats pause for review if the provider changes.
- `docker exec waypoint-build cmake -S /src -B /home/builder/build -G Ninja` and `docker exec waypoint-build cmake --build /home/builder/build --parallel 1` passed. The first `docker exec waypoint-build ctest --test-dir /home/builder/build` passed the simulated Codex-to-Claude switch, then failed on the queued Edit click in `windowLoadsAndAnswersTheKeyboard` (10/11 suites). The combined run above covers subsequent changes to search and the queue. No live requests or security review.
- See the recovery entry for the scroll fix and final checks. No push.

### 2026-12-18 — Codex — macOS planning on `dev/browser-usability-fixes`

- `d16e9f0` added the [macOS roadmap](docs/macos-roadmap.md) and linked it from the README and feature matrix. Proposed Apple silicon first, a shared Qt UI, Finder launch as the first milestone and direct distribution. No platform support has shipped.
- `git diff --cached --check` passed. A Python link check verified all 20 local links across those three files. Documentation only, so no build or runtime tests were run. Live AI checks and security review are deferred at the owner's request.
- Keep Linux as the focus. When porting starts, separate both file pickers from the Linux portal and make DBus Linux-specific in CMake. Preserve the existing Linux portal and WebEngine tests.

### 2026-12-18 — Codex — Browser usability and comparison results

- Fast-forwarded the previous feature branch and local main. Created `dev/browser-usability-fixes` from `origin/main` at `da7c1b1`. Kept the existing stash.
- `41c95b9` fixed malformed links aborting both page readers in `src/research-page.js` and `chromium/page-agent.js`. Reproduced both failures with `node tests/page_links.mjs`, which now passes. `node --check tests/chromium_workflow.mjs` passed. The full legacy bridge workflow was not run because the build container lacks Node.
- `b2bb6cc` added `FindBar.qml`, fixed split closure and media suspension in `Main.qml`, `BrowserTab.qml` and `tablifecycle.cpp`, and updated shared source opening, mixed sorting and displayed-order CSV in `AgentPane.qml` and `ResultTableCard.qml`. Improved settings validation, provider labels and Ctrl+K results. Added offscreen UI and Linux WebEngine regression tests.
- Configured with `docker exec waypoint-build cmake -S /src -B /home/builder/build -G Ninja`. Built with `docker exec waypoint-build cmake --build /home/builder/build --parallel 1` to fit the 2 GB Linux VM. `docker exec waypoint-build ctest --test-dir /home/builder/build --output-on-failure -R 'browser_polish_tests|settings_import_tests'` passed 2/2. A later Qt list handling failure in the new search test was fixed and verified with `docker exec waypoint-build ctest --test-dir /home/builder/build --output-on-failure -R '^browser_polish_tests$'`.
- Initial full runs passed 10/11 suites. Corrected the Hyprland mock race, search-enabled planning responses and earlier-table expectations in `tests/waypoint_tests.cpp`. Gave the iframe fixture a fresh regular tab and released obsolete windows during simulated restarts after intermittent renderer timeouts and evidence of memory pressure.
- The first complete run passed 11/11 suites in 71.94 seconds. A repeat exposed a delayed scroll callback accessing a closed companion. `ac61ccd` guards the scroll target and coalesces queued updates in `src/AgentPane.qml`.
- Rebuilt with `docker exec waypoint-build cmake --build /home/builder/build --parallel 1`. Then `docker exec waypoint-build ctest --test-dir /home/builder/build --output-on-failure` passed 11/11 suites in 71.48 seconds and `docker exec waypoint-build ctest --test-dir /home/builder/build --output-on-failure -R '^waypoint_tests$'` passed again in 57.68 seconds. The container OOM kill count held steady. Two individual tests skipped PDF extraction (Poppler missing) and opt-in live Antigravity requests.
- Updated the README, setup instructions, feature matrix and manual tests. Next run desktop cases 8–9 in `docs/manual-tests.md`, especially live screen sharing and narrow-window layouts. Native desktop rendering and live provider calls remain unverified.

### 2026-12-18 13:30 UTC+2 — Antigravity (Gemini) — Live progress UX, comparison table polish, pinned composer, autonomous browsing, Wikipedia load-timeout fix, and fast `agy` teardown
- **Branch**: `dev/antigravity-cli-provider` (uncommitted local edits on top of `39e4192`, pending user confirmation to commit & push).
- **Summary of rounds**:
  1. **Live behind-the-scenes progress & comparison table UX**:
     - `src/backend.{h,cpp}` & `src/researchgroup.{h,cpp}`: Added `activity` and `elapsedSeconds` `Q_PROPERTY`s with 1s timers and real-time `agy` `stream-json` NDJSON event parsing (`init`, `search_web` with `step_index` deduping, tools, `agent_response`, `thinking`, `result`); added explicit `result_table` required-key guidance (`title`, `columns`, `rows`) to prevent 34s schema-validation retries, and tightened research search budgets.
     - `src/ResultTableCard.qml`: Added `openUrls(var urls)` signal, `sourceUrls`, `openTableTabsButton` (`Open tabs (%1)`), content-aware column widths, multi-line wrapping with tooltips, and inline `↗` per-row source links.
     - `src/AgentPane.qml`: Added live `companionProgressBanner` (stage, `activity`, elapsed time) and wired `ResultTableCard.onOpenUrls` to `openComparisonTabs()`.
  2. **Pinned composer, autonomous browsing, and Auto-mode clarifying routing**:
     - `src/AgentPane.qml`: Wrapped middle transcript/table/chip body in `companionBodyScroll` (`ScrollView`, `Layout.fillHeight: true`) with `companionComposerFooter` pinned at the bottom so long tables/chips never push the composer off-screen; added inline `Allow safe steps` (`allowAutonomousStepButton`) on step approval cards.
     - `src/BrowserPermissionsDialog.qml`: Added one-click `Autonomous browsing` preset (`autonomousPresetButton`) setting all 7 safe browsing keys (`worker_link`, `navigate`, `switch_tab`, `scroll`, `select`, `type`, `click`) to `"allow"` for the selected scope, with responsive `ScrollView` sizing.
     - `src/backend.cpp`: Refined `automatic` routing prompt so clear single-page tasks route directly to `operate`, quick lookups to `answer`/`research`, explicit parallel tasks to `delegate`, and genuinely ambiguous multi-item comparisons ask a brief clarifying question via `answer`.
  3. **Forensic Operate timeout & `agy` teardown fixes**:
     - Diagnosed Wikipedia Operate Step-2 failure: Waypoint's `AgentPane.qml` `inspect()`/`inspectVisiblePages()` aborted after `32 × 350ms` (11.2s) while `page.loading` waited on lazy images/favicons even when the DOM was already interactive. Updated `AgentPane.qml` to allow inspection once `loadProgress >= 80` after a short grace period and raised the hard timeout to `85 × 350ms` (~30s).
     - Diagnosed 48.6s Step-1 `agy` latency (`cli-20261218_130634.log`): 13.7s cold start + 10.0s `aicode:fetchConfig` timeout + 14.8s pre-inference setup + 5.1s LLM generation + **5.0s dead teardown hang** (`Language server shutdown timed out` after `{"event":"result",...}` was already emitted). Updated `src/backend.{h,cpp}` to terminate the lingering `agy` process immediately once the terminal `result` event arrives, saving 5.0s on every `agy` call.
     - Added unit tests in `tests/multi_provider_tests.cpp` (`antigravityStreamActivityAndResearchGroupProgress`, `autoModeRoutingPromptAndSchemaContract`, `antigravityCompletesImmediatelyOnResultEventWithoutWaitingForShutdown`) and UI/layout regression checks in `tests/waypoint_tests.cpp`; synced `src/i18n/en.json` with `da.json` parity.
- **High-value roadmap item (next speedup)**:
  - **Persistent `agy --input-format stream-json --output-format stream-json` session across multi-step Operate turns**: Keeping one warm `agy` process alive per active task/chat (sending one NDJSON `user` message per turn instead of respawning `agy` on every step) will eliminate the ~38.5s cold-start + `fetchConfig` overhead per step and unlock server-side prompt caching (`cache_read_tokens > 0`), dropping Operate step latency from ~49s to ~3–5s.

### 2026-12-18 11:20 UTC+2 — Antigravity (Gemini) — Fix `agy` `stream-json` prompt contract (PR #13 Copilot review) and `ProviderOnboardingDialog` card overlap
- **Branch**: `dev/antigravity-cli-provider` (uncommitted local edits on top of `39e4192`, pending user confirmation to commit & push).
- **Root causes found**:
  1. Verified live against `/usr/bin/agy` and official headless docs: `agy -p -` treats `"-"` as the literal prompt string and ignores stdin (`"How can I help you today?"`), whereas `--input-format stream-json --output-format stream-json` officially reads NDJSON `{"event":"user","message":{"content":...}}` from stdin, preserves `--json-schema`, avoids argv size limits/exposure, and emits a terminal `{"event":"result","result":{...}}` line.
  2. In `ProviderOnboardingDialog.qml`, putting both `MouseArea` and `ColumnLayout` as direct children of `Frame` prevented `Frame.contentItem` from sizing to the `ColumnLayout`, collapsing each card's height so text overlapped adjacent cards and clipped `Antigravity CLI` off the bottom.
- **Files changed**:
  - `src/agentprovider.cpp`: Switched `antigravity` invocation from `-p -` to `--input-format stream-json --output-format stream-json` with compact NDJSON `user` event on stdin; added `parseAntigravityEnvelope()` to unwrap `{"event":"result","result":{...}}` (with direct JSON fallback).
  - `src/ProviderOnboardingDialog.qml` & `src/ModelPickerDialog.qml`: Set `Frame.contentItem: ColumnLayout` + non-visual `TapHandler` for card selection, indented card sublabels cleanly, and bound scroll body widths to `availableWidth`.
  - `tests/multi_provider_tests.cpp`: Hardened `fakeAntigravityScript` to reject `-p`/`-`, require `--input-format stream-json --output-format stream-json`, parse the stdin NDJSON `user` event `content`, assert exact consumed prompts, test both stream-json and direct-json error envelopes, and added opt-in `WAYPOINT_LIVE_AGY=1` `liveAntigravitySmokeTest()`.
  - `tests/waypoint_tests.cpp`: Added assertions in `windowLoadsAndAnswersTheKeyboard` verifying all 4 `providerCard-*` items render with `height >= 50` and zero vertical overlap.
  - `src/backend.{h,cpp}`, `src/researchgroup.cpp`, `src/i18n/en.json`: Added explicit `timedOut` state so timeouts report `"%1 timed out before finishing. Try a faster model or lower reasoning effort."` instead of a misleading login/connection error; added search-budget guidance (`3-4` / `3-5` focused queries) to research prompts and disabled external tool calls in non-research prompts so `agy` research workers don't spiral past the 240s timeout.
- **Build/test status (ThinkPad native x86-64, Qt 6.12.1)**:
  - `bin/build` — **passed** with zero warnings.
  - `ctest --test-dir build -E '^waypoint_tests$' --output-on-failure` — **passed 10/10** (3.85s, including `multi_provider_tests`).
  - `WAYPOINT_LIVE_AGY=1 build/multi_provider_tests liveAntigravitySmokeTest` — **passed** against real `/usr/bin/agy` (`WAYPOINT_OK`, 4.64s).
  - `QT_QPA_PLATFORM=offscreen build/waypoint_tests englishCatalogListsEveryString catalogsMatchTheEnglishOne windowLoadsAndAnswersTheKeyboard` — i18n checks **passed**; `windowLoadsAndAnswersTheKeyboard` passed the new 4-card `providerOnboardingDialog` non-collapse/non-overlap check (line 3214–3238), then hit the pre-existing offscreen-GLX iframe timeout at line 3305.
  - Installed updated binary via `cmake --install build --prefix ~/.local`.
- **Next concrete task**: Manual desktop verification of `ProviderOnboardingDialog` and a live Antigravity CLI chat in Waypoint on the ThinkPad, then commit & push to `dev/antigravity-cli-provider` (PR #13) once approved.

### 2026-12-17 18:54 UTC+2 — Antigravity (Gemini) — Add Google Antigravity CLI (`agy`) provider and fix onboarding/model picker dialog scrolling
- **Branch**: `dev/antigravity-cli-provider` (branched off `main` `aaa4bb6`).
- **Motivation**: Live ThinkPad testing showed only Codex and Claude visible in the provider picker (the `ScrollView` self-referencing `implicitHeight` binding clipped lower provider cards on laptop screens), and the user requested Antigravity (`agy`) as a first-class provider option.
- **Files changed**:
  - `src/agentprovider.cpp`: Added `antigravity` (`agy`) provider alongside `codex`, `claude`, and `gemini` with verified non-interactive flags (`--output-format json --disable-slash-commands --sandbox --json-schema <schemaFile> [--model <id>] [--effort <level>] -p -`), curated `agy` models (`gemini-4-neon-*`, `gemini-4-hydrogen-*`, `gemini-4-carbon-*`, `gemini-pro-orchestrator-neon`, `claude-sonnet-5-5-medium`, `claude-opus-5-5-medium`), `low`/`medium`/`high`/`xhigh` effort options, exact `agy` JSON envelope parsing (handling `status: "ERROR"` even on exit 0 and `usage.cache_read_tokens`), and clear error messages.
  - `src/ProviderOnboardingDialog.qml` & `src/ModelPickerDialog.qml`: Fixed circular `ScrollView` `implicitHeight` height bindings (`Layout.preferredHeight: Math.min(providerColumn.implicitHeight + 6, ...)` and `contentHeight`), enabled visible `ScrollBar.AsNeeded`, tightened card padding so all four providers fit cleanly on laptop displays, and auto-selected the first installed CLI during first-run onboarding if `codex` is absent.
  - `src/AgentPane.qml`, `src/browsersettings.cpp`, `src/i18n/en.json`, `docs/feature-matrix.md`: Added Antigravity display/short names, settings search keywords (`antigravity`, `agy`), synchronized `en.json` (`1078` keys, plurals preserved, `da.json` parity verified), and updated feature matrix.
  - `tests/multi_provider_tests.cpp`: Added `fakeAntigravityScript`, expanded the full Ask/Operate/Delegate/ResearchGroup + env-isolation test matrix to all 4 providers (20 logged calls, zero leaked credentials), and added unit coverage for `agy` error envelopes with `cache_read_tokens`.
- **Build/test status (local `waypoint-build` Docker Arch Linux amd64, Qt 6.12.1)**:
  - `docker exec waypoint-build cmake --build /home/builder/build --parallel 1` — **passed** with zero warnings across all 11 binaries.
  - `docker exec waypoint-build ctest --test-dir /home/builder/build -E '^waypoint_tests$' --output-on-failure` — **passed 10/10** (11.75s, including `multi_provider_tests` in 3.93s).
  - `docker exec -e QT_QPA_PLATFORM=offscreen waypoint-build /home/builder/build/waypoint_tests englishCatalogListsEveryString catalogsMatchTheEnglishOne` — **passed 4/4** (94ms).
  - Native x86-64 GitHub Actions CI queued on PR #13.
- **Manual testing needed (ThinkPad)**: Pull and build, verify all 4 providers (`OpenAI Codex`, `Claude Code`, `Gemini CLI`, `Antigravity CLI`) are visible in onboarding and the model picker, select `Antigravity CLI`, and run a live chat/operate turn against your signed-in `agy` CLI.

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
