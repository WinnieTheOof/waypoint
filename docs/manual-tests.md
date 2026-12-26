# Waypoint Manual Test Suite

A living manual test suite and pass tracker for verifying Waypoint end-to-end on real Linux desktops. Update the **Test Run Log** below whenever you run a pass or add new test cases.

## How to Run and Record Results

1. Build and install (or launch directly from `./build/waypoint`):
   ```bash
   bin/build
   cmake --install build --prefix ~/.local
   ```
2. Optionally start with a clean profile (`waypoint --profile manual-test`) when checking first-run onboarding or default permissions.
3. Run one or more test cases below and record each result in the **Test Run Log** with:
   - **Date** (`YYYY-MM-DD`)
   - **Branch / Commit** (e.g. `main` `8707323`)
   - **Machine / OS** (e.g. ThinkPad, Omarchy Linux x86-64)
   - **Provider / Model** (e.g. `Antigravity CLI · medium`)
   - **Result** (`Passed`, `Partial`, `Failed`, `In progress`, or `Pending`)
   - **Notes** (regressions, timings, or linked issue numbers)

---

## Reusable Test Cases

### 1. Provider Onboarding & Switching

**Setup:** Open `waypoint://settings/providers` (or launch a fresh profile to trigger the first-run picker).

**What to verify:**
- All 4 provider cards (`Antigravity CLI`, `OpenAI Codex`, `Claude Code`, `Gemini CLI`) render cleanly with no overlapping text or clipped buttons.
- On a fresh profile choose **Browse without AI**. Quit and reopen the same profile. The picker should stay closed, and a new tab should still accept an address.
- Open **Companion**, enter a short draft, then press **Send**. Setup should open with the draft intact. Cancel and check that it stays intact.
- Only installed tools can be selected. **Re-check CLIs** detects a newly installed tool. Check sign-in separately. Choose **Use provider** and confirm the draft still waits for an explicit send.
- Click the provider name below **Companion**, choose a different installed tool and confirm. Verify the name updates and persists across restart. Use **Settings → Switch AI provider** to switch back. Check that the model and effort settings stay separate.
- Switching model / effort level in the Companion toolbar updates and persists for the next prompt.

---

### 2. Auto-Mode Web Comparison + Table, Chart, and Open Tabs

**Mode:** `Auto`

**Prompt:**
> Compare the ThinkPad X1 Carbon Gen 12, Framework Laptop 13 (AMD), and MacBook Air M3 on weight (kg), battery capacity (Wh), and Linux support. Give a brief summary plus a comparison table with numeric columns for weight and battery, and include a source URL for each row.

**What to verify:**
- Live progress banner shows stage, streaming activity (e.g. web search count), and elapsed time while running.
- Comparison table renders cleanly in the narrow Companion sidebar (wrapped text, tooltips on hover, horizontal scroll if needed, no unreadable stubs).
- **Chart** toggle renders numeric columns (weight / battery) and switches between **Bar** and **Line**.
- **Open tabs (N)** button opens all unique row source URLs in browser tabs in one click, and per-row `↗` / **Open** buttons open individual sources.
- Composer footer stays pinned and usable at the bottom of the Companion sidebar with the table, action buttons, and follow-up chips visible.

---

### 3. Live Operate + Autonomous Browsing (Wikipedia)

**Mode:** `Auto` (or `Operate`)

**Prompt:**
> Open https://en.wikipedia.org/wiki/ThinkPad, navigate to the History section, and tell me the year the first ThinkPad was introduced.

**What to verify:**
- Companion routes to live browser operation and proposes opening Wikipedia.
- Set tab switching to **Block**. Choose **Allow safe steps**, check the approved site and blocked category, then cancel. Confirm no step ran. Reopen and choose **Apply to this task**. Verify routine actions continue automatically and the tab switch stays blocked.
- Open **Auto steps on** to review the permissions. Check a different site prompts for approval. Use **Take over** to stop and return to the tab, then verify the next task has the original defaults.
- Companion navigates to the History section and reports the correct introduction year (`1992`). Verify the result is below the last action. Reopen the chat and check the same finding is still there.
- On a synthetic test page check that payment controls, form submissions and Enter pause for review. Keep credentials and real payments out of the test.

---

### 4. Multi-Page Operate (GitHub Trending)

**Mode:** `Auto` (or `Operate`)

**Prompt:**
> Open https://github.com/trending?since=weekly, find the top Rust or C++ repository listed, open its repo page, and report its star count, license, and a 2-sentence summary of what it does.

**What to verify:**
- Companion opens GitHub Trending, identifies the top Rust or C++ repository, and navigates to its repository page.
- Reported star count, license, and 2-sentence summary match the live repository page.
- Visual step highlighting and progress updates remain clear across the page transition.

---

### 5. Parallel Multi-Tab Delegation + Numeric Chart + Open Tabs (Headphones)

**Mode:** `Auto` (or `Delegate`)

**Prompt:**
> Use parallel workers in separate tabs to compare the Sony WH-1000XM5, Bose QuietComfort Ultra, and Apple AirPods Max (USB-C) on weight (g), claimed ANC battery life (hours), and wired USB-C audio support. Return a concise summary plus a comparison table with numeric columns and source URLs.

**What to verify:**
- Companion spawns parallel worker tabs (3 separate tabs) cleanly and shows per-worker progress.
- Final synthesis includes a concise summary plus a comparison table with numeric columns (`Weight (g)`, `ANC battery life (hours)`) and valid source URLs.
- **Chart** plots the numeric columns accurately and **Open tabs (N)** opens the source URLs cleanly.

---

### 6. Citation / Fact Verification on a Live Source

**Mode:** `Auto` (or `Operate`)

**Prompt:**
> Open https://en.wikipedia.org/wiki/Attention_Is_All_You_Need and verify this claim: "The Transformer paper was published in 2018 by OpenAI and introduced recurrent attention layers." Point out every inaccuracy using only what is on the page.

**What to verify:**
- Companion opens the live Wikipedia article and checks the claim strictly against the page content.
- Identifies all three inaccuracies: published in **2017** (not 2018), by **Google** researchers (not OpenAI), and introduced **self-attention / Transformer architecture without recurrence** (not recurrent attention layers).
- No fabricated citations or unsupported claims outside the page.

---

### 7. Meetings Audio Capture & Offline Transcription

**Setup:** Open `Library → Meetings` or press `Ctrl+Shift+M`.

**What to verify:**
- Audio source selector works for microphone, desktop audio, or both (e.g. capturing audio played from a phone or call).
- Recording starts, shows live status, and stops cleanly.
- Offline `whisper.cpp` transcription produces an accurate transcript without requiring cloud upload.
- Choose a local model. Record a short decision and an explicit commitment such as “We approved the design. Sam will send the link on Friday.” Stop and save. Check the new tab for key points and a suggested task. Verify the source link, completion, reopening and dismissal across restarts.
- Add a personal task, then delete the source meeting. Only its linked tasks should disappear. Verify private windows show no dashboard data.
- Turn automatic transcription off and save a second recording. Verify it stays as audio until **Transcribe**. Test cancellation, missing models, retries and dictation separately.
- Generating AI meeting notes summarizes the transcript cleanly and saves to the meeting entry.

---

### 8. Everyday browser controls

1. Open a page with several occurrences of the same word. Press **Ctrl+F**, enter that word, and verify that **Enter** and **Shift+Enter** cycle in opposite directions and update the match count. Search for a missing word and check for **No matches**. Press **Esc** and verify that the page receives keyboard input.
2. Open two more tabs and split the view. Close the active side. The other page should fill the window. Reopen the closed tab with **Ctrl+Shift+T** and confirm that one press of **Ctrl+Shift+S** splits the view again.
3. Press **Ctrl+K**, search for keyboard shortcuts and select the result. Enter a shortcut that is already assigned, select **Apply**, and check that the rejected entry remains available for correction. Repeat with an invalid homepage and a custom search URL missing `%s`.
4. During a silent screen share, switch tabs and wait past the configured idle timeout. Verify that sharing continues. Set **Never suspend background tabs** and confirm that previously suspended tabs wake up.

### 9. Saved comparison results

1. Save a comparison with several source links, including a repeated link, then open it in **Library → Reports**.
2. Sort a column in each direction and check that copied and exported CSV rows follow the order on screen. Check that empty cells sort last. Select the heading a third time to restore the original order.
3. Open an individual source, then return to the report and choose **Open tabs**. Verify that each distinct source opens once in regular tabs and the first one gets focus.

---

### 10. Session recovery and tab crashes

1. Use a disposable regular profile with **Restore previous session**. Open three distinct web pages, pin one, select another and split the view. Quit normally and relaunch. Check that the selected tab, split partner and pin return without a prompt.
2. With no downloads, recording or other work in progress, force quit only the disposable browser instance. Relaunch the same profile. Check that the recovery list appears before any saved page loads. Close the window without making a choice. On relaunch the same list should return.
3. Uncheck one page and choose **Restore selected**. Confirm that the omitted page stays closed on the next normal launch. Repeat the interruption and choose **Start fresh**. Verify that old tabs stay closed and saved chats remain available.
4. Check a private window and a different regular profile between attempts. Neither should see or change the recovery list. Check the blank and homepage startup options separately.

---

### 11. Selective workspace context and schedule editing

Use a disposable regular profile with fictional data. Keep requests unsent.

1. Add a task, a project description and a profile note. Open **Context** from a new tab. Deselect notes, projects and meeting points. Verify that only tasks remain in the preview and the Markdown file retains everything. Deselect tasks too and verify that attachment is disabled.
2. Select tasks and attach. Verify the draft survives, the saved-memory switch is hidden and no request starts. Remove the attachment and check that the original switch setting returns.
3. With a configured test provider, create a routine due tomorrow and pause it. Rename it without moving the time, then edit the delay. Verify the local next-run time and pause state after a restart. Cancel a further edit and confirm no change. Remove the test routine while still paused.
4. If there is a completed one-time routine, edit its name with **Leave unscheduled** checked. Verify that it stays under **Past**. Check both dialogs at the smallest window size.

### 12. First routine

1. In a fresh profile, choose **Browse without AI**. Open **Routines** at the narrowest window size. Use Tab and Enter to open each timed example and check the suggested frequency.
2. Edit the question and choose **Set up AI**. Cancel setup and verify the edited draft remains open. Cancel the draft and confirm the list is still empty.
3. With a configured test provider, choose the weekly example and set a start delay of 1,440 minutes. Select **Schedule** once. Check that one item appears. Filter by an unrelated term and check for **Clear filters**. Remove the test item before it runs and confirm the examples return.
4. Create an hourly routine with the first run tomorrow. Choose **Calendar**, select tomorrow and check the first local time and run count. Pause the routine, confirm its calendar entries disappear, then find it under **Paused** and remove it.

### 13. Proactive agents

1. With **Browse without AI**, create an agent for **When I add a task**. Enter `Linux` as the filter and a public question about browser releases. Verify that automatic runs are unavailable.
2. Add an unrelated task and then “Review LINUX support”. Check for one suggestion on the dashboard and in the sidebar. Open **Review**, read the matched task and question, close Waypoint and reopen the same profile. The suggestion should still be there.
3. Dismiss the suggestion and check the count disappears. Add another match and mark its source done. Confirm it disappears too. Check that pausing the agent suppresses new matches.
4. With a configured test provider, open an editable **After a Linux meeting** example. Verify that automatic runs start unchecked. Import synthetic speech with a matching title and transcribe it. Check the compact dashboard. Retranscribe the same meeting and check for duplicate suggestions. Check that a private window shows none.
5. For an authorized provider test, opt into automatic research with a dedicated test agent. Check the first new match saves a report and a history entry. Verify a second match within an hour waits for review. Switch providers and verify the new provider receives no automatic run. Remove the test agents.

### 14. Upcoming meetings and reusable tasks

1. Create a test calendar export with two timed meetings and a weekly series. Use a meeting starting within 15 minutes. Open **Meetings → Upcoming**, select the file through the desktop portal and cancel the preview. Reopen the profile and verify no calendar was linked.
2. Create a review-only calendar agent matching the first event title. Link the file. Verify the reminder on both dashboards, one pending research suggestion and no automatic provider use. **Set up recording** should only open setup with the meeting title. Cancel before capture.
3. Replace the file with an export cancelling the first event. Refresh and check the reminder and suggestion disappear. Disconnect, reopen the browser and verify the source file still exists. Check private windows show no calendar information.
4. On a dashboard follow-up choose **⋯ → Create skill**. Check the draft, cancel, then try saving a version with any personal details removed. Verify the original task remains, the skill appears under **Saved skills**, and no message is sent.

### 15. Compact companion replies

1. Open a chat with a reply longer than 1,800 characters and a source link in the middle. Confirm the preview includes the opening, ending and link. Use **Copy result** and verify the middle is present in the copied text.
2. Focus **Show full replies** with Tab, press Space, scroll halfway down and switch chats. Return to the long reply and check the same passage is visible. Repeat after a clean restart and a resize. Confirm pending approvals and follow-ups stay visible.

### 16. Workspace search and activity

1. In a regular profile press Ctrl+K and search a task by text, a meeting by key point, an agent by its keyword and a linked event by title. Open each result using Enter. Verify a task opens for review and an agent opens without running. Repeat the searches in a private window to check isolation.
2. With two active research jobs and a completed run, open a new tab. Check the Activity entries, hide history and open one active job. Confirm the selected job is the one shown and the other keeps running.
3. Use `waypoint://meetings`, `waypoint://calendar`, `waypoint://agents` and `waypoint://routines` at narrow and wide sizes. Check keyboard focus, translated labels and scrolling with a long list.

### 17. Floating dashboard

1. Choose **Float dashboard** on a new tab. Hide the companion, switch tabs, then minimize and restore Waypoint. Check window stacking, keyboard focus and the minimum size on the ThinkPad with fractional scaling. Record the desktop and display protocol used.
2. Add a task with Enter. Verify it appears on the new tab and checking it off there removes it from the floating window. Open a recent run in the main window. Confirm the floating window stays usable and **Hide history** keeps active jobs visible.
3. Open **Record**, check that setup needs confirmation and cancel. During a separate, consented test recording, verify the timer and pause controls. Close the floating window and confirm capture continues. Reopen it from the companion **⋯** menu and use **Stop and save**.
4. Close Waypoint with the dashboard open and verify both windows close. Check a fresh private session has no dashboard controls or previous tasks.

## Test Run Log

| Date | Branch / Commit | Machine / OS | Provider / Model | Test | Result | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 2026-12-18 | `main` `8707323` | ThinkPad, Omarchy Linux x86-64 | Antigravity CLI · medium | 1. Provider onboarding & switching | **Passed** | All 4 cards render cleanly; switching works. |
| 2026-12-18 | `main` `8707323` | ThinkPad, Omarchy Linux x86-64 | Antigravity CLI · medium | 2. Laptop comparison table/chart/Open tabs | **Passed** | Clean summary, comparison table, discrepancies section, Chart + Open tabs (3) worked. |
| 2026-12-18 | `main` `8707323` | ThinkPad, Omarchy Linux x86-64 | Antigravity CLI · medium | 3. Wikipedia live Operate + Allow safe steps | **Passed** | Opened Wikipedia, navigated to History, answered 1992 (companion completion note polish tracked in #16). |
| 2026-12-18 | `main` `8707323` | ThinkPad, Omarchy Linux x86-64 | Antigravity CLI · medium | 4. Multi-page Operate (GitHub Trending) | **Passed** | Opened Trending, picked top Rust repo (`Ray-lea/Argus`), opened repo page, accurately reported `25.5k` stars, `AGPL-3.0`, and concise summary. |
| 2026-12-18 | `main` `8707323` | ThinkPad, Omarchy Linux x86-64 | Antigravity CLI · medium | 5. Headphones 3-tab parallel delegation | **Partial (1/3 workers succeeded)** | Spawned all 3 tabs cleanly; Apple AirPods Max (USB-C) succeeded (`386.2 g`, `20 h`, USB-C lossless audio from `apple.com/airpods-max/specs/`); Sony WH-1000XM5 and Bose QuietComfort Ultra workers failed with `"The worker's page did not respond."` (follow-up needed: worker resilience/fallback on heavy or bot-gated OEM product pages + richer comparison/review write-up). |
| 2026-12-18 | `main` `8707323` | ThinkPad, Omarchy Linux x86-64 | Antigravity CLI · medium | 6. Citation / fact verification on live source | **Passed** | Opened Wikipedia and caught all 3 deliberate inaccuracies (`2017` not `2018`, `Google` not `OpenAI`, no recurrence / self-attention instead of recurrent attention). |
| 2026-12-18 | `main` `8707323` | ThinkPad, Omarchy Linux x86-64 | Antigravity CLI · medium | 7. Meetings audio capture & offline transcription | **Passed** | Captured audio from phone and transcribed locally with `whisper.cpp`. |
| 2026-12-18 | `dev/browser-usability-fixes` | Linux desktop | Any | 8–9. Browser controls and saved comparisons | Pending | Added for the next desktop pass. Check live sharing and narrow-window layouts. |
| 2026-12-19 | `dev/browser-usability-fixes` | Linux desktop | Local tools | 1 and 10. Provider controls and session recovery | Pending | Check desktop shortcuts, launch and recovery using a disposable profile. |
| 2026-12-19 | Desktop preview | Local speech model | Offline | 7. Automated transcription and dashboard tasks | Pending | Check real speech, cancellation and task accuracy. |
| 2026-12-21 | `dev/browser-usability-fixes` | Linux desktop | Offline | 12. First routine | Pending | Check keyboard access and scrolling at laptop scale. |
