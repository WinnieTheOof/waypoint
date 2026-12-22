# Waypoint on Linux

Build Waypoint on Linux with a C++17 compiler, CMake, and Qt 6.9 or newer. On Arch and Omarchy, install `base-devel`, `cmake`, `qt6-base`, `qt6-declarative`, `qt6-svg`, and `qt6-webengine`. From the repository root, run the following commands to install the browser for your user account.

```sh
bin/build
cmake --install build --prefix ~/.local
~/.local/bin/waypoint
```

You can also open **Waypoint** from the app launcher. Choose **Browse without AI** on first launch to open the full browser workspace. Waypoint remembers this choice for the profile and starts with the companion closed. You can still record and transcribe meetings locally. Scheduled research waits for provider setup. Overdue runs become eligible again once you choose a provider.

To enable AI later, open **Companion → Set up AI**. To switch providers, click the provider name below **Companion**, open **Settings → Switch AI provider**, or press **Ctrl+K** and search for “switch provider”. The direct address is `waypoint://settings/providers`. A message you draft before setup stays in the composer so you can review it and press **Send** yourself. Install and sign in to the command-line tool separately and make sure it is on your desktop session’s `PATH`. **Re-check CLIs** detects installed programs without checking sign-in status. Select an installed tool and choose **Use provider**. For Codex, run `codex login` and verify with `codex login status`. Waypoint has its own browser profile, so sign into websites inside Waypoint as needed.

Use `waypoint --profile work` for a separate local profile, or `waypoint --private` for an off-the-record browser window. Private sessions keep web cookies and site data in memory and skip local browsing history and session restore. Sending a task still shares the chosen context with your selected provider.

When a page asks for a permission, Waypoint shows the site and the capability. For permissions that support saved decisions, select **Remember for this site** before allowing or blocking. Open **Library → Site permissions** and choose **Ask again** to clear a decision for future requests. Private windows ask without saving decisions, and delegated workers are denied site permission requests.

## Recover tabs after an interruption

With **Restore previous session** selected in Settings, a normal restart returns to the active regular tab and its split partner. Waypoint saves web addresses, pinning and groups. Private windows and temporary worker tabs stay out of the saved session. Blank tabs, page contents, form entries and scroll positions are not saved.

If Waypoint closed unexpectedly, it asks which tabs to reload before opening saved pages. Uncheck any suspect pages and choose **Restore selected**, or choose **Start fresh** to discard the saved tabs. Closing the window without choosing keeps the recovery list for next time. The blank page and homepage startup options bypass recovery.

If only one tab stops responding, use **Reload tab** on that page. Other tabs can stay open.

## Work with the companion

Regular **Operate** tasks and individual delegated workers can reuse the selected CLI between steps. Private windows keep one process per request. See [Operate sessions](operate-sessions.md) for the Codex configuration choice, compatibility fallback, timing checks and opt-out.

Describe the outcome and press **Enter** or **Send**. In the default **Auto** mode, the companion can answer from your context, propose a page action, research the public web, or draft a plan for parallel workers. Review browser actions and worker plans before they start. Use the mode picker to choose a workflow yourself. **Shift+Enter** adds a new line in the composer.

- **Operate** starts a browser task. Describe the outcome in your own words. Waypoint can inspect a live page, propose a click, type into a standard text field, choose a dropdown option, scroll, open a page in a new tab, or switch to an existing tab. Approve a step and the companion inspects the result before proposing the next step. Use **Stop task** to end it.
- Use **Companion menu → Switch companion** to create or choose a named set of instructions, set a custom badge/color avatar, and attach local reference files or folders for that companion. **Attach sources** adds page excerpts from open tabs to a question or research synthesis. The delegated workers read their assigned pages separately.
- Click the model name next to **Permissions** in the composer (or visit `waypoint://settings/models`) to pick a model and, where supported, reasoning effort for the current chat or as the profile default. Private windows keep model choices only for that session.
- Type `@` and part of a tab or saved chat title in the companion composer. Use **↑** and **↓** to select a result, then **Enter** to attach an excerpt. **Esc** dismisses the picker. Tab mentions leave your current page open, and chat mentions use recent exchanges from the selected chat.
- **Auto**, **Ask**, **Research**, and **Delegate across tabs** include an excerpt of the visible browser page by default in regular profiles. The **Sharing** row lists the page titles, including both web pages in split view. Uncheck it or choose **×** to leave the visible pages and their addresses out of the next message. This stays off until you recheck it or switch chats. Explicit attachments, earlier conversation and already queued messages stay as they were. Private windows start with this control cleared. Choosing **Operate** explicitly gives the companion access to the starting page shown beside **Operate on**. It can inspect additional tabs you approve.
- To send a passage, select it in the page, open **Attach sources**, choose the tab, and click **Attach selected text**. Clear the visible-page control to use the selected passage as its page context.
- In **Attach sources**, choose **Choose files…** or drop UTF-8 text, HTML, RTF, code/config files, and PDFs onto the drop area. The chooser uses the Linux desktop portal. Waypoint includes the filename and up to 4,000 characters from each document when you send the message. PDF extraction uses `pdftotext` from Poppler (`poppler` on Arch and `poppler-utils` on Debian). It reads the first 12 pages of PDFs up to 32 MB. Attach text-based PDFs for this workflow. Local folders can also be attached as per-companion reference files (up to 12 readable text/code files and 12,000 characters).
- **Delegate across tabs** asks the companion to split a goal into two or three assignments. Review the starting addresses and select **Start workers**. Each worker opens a separate tab, reads up to three live pages on its approved site, and sends findings to a final comparison turn. Workers can request approval to use a search field, dropdown, button, or scroll. They use a temporary guest profile by default. Choose **Use this profile’s site sign-ins** in the plan review to let this run read pages using your existing browser session. Select a worker in the companion to see its tab. This makes multiple requests against the signed-in provider account’s allowance.
- **Research** searches for first-party and independent sources in parallel, then combines what they found. It uses live public search. Visible-page text is included during final synthesis with the research reports.
- **Save report** adds the result to **Library → Reports**. Use **Export result to Downloads** in the companion menu for a Markdown file. The library also holds local bookmarks, browsing history, and recent tasks. In **Task history**, open a run to review the request and outcome or load its instructions to run again. Private windows skip task recording.

Open a saved report to copy it, export Markdown or PDF to Downloads, or continue the conversation that produced it. The report search includes the body. The companion menu can also export the latest reply directly. PDFs render report text, headings, lists, and tables locally.

## Choose what the browser can do automatically

Open **Permissions** next to **Attach sources**. Choose **Ask**, **Allow**, or **Block** for opening pages, switching tabs, scrolling, dropdowns, typing, clicking, and following links in worker tabs. Use **New tasks** to save profile defaults, or **This task** to change the current job’s remaining steps. **Reset choices** restores the defaults. Private windows keep their choices for that window.

In **Operate**, choose **Allow safe steps** when a routine action is waiting. Check the sites and action categories, then choose **Apply to this task**. Canceling leaves the step pending. Both this shortcut and the **Autonomous browsing** preset preserve existing **Block** choices. While a task runs, choose **Auto steps on** or **Review steps** to inspect and change its permissions. **Stop** ends the task. **Take over** also returns you to the task tab. Neither undoes actions already taken.

Automatic actions are limited to the starting site and sites you named or approved. A change of protocol, host or port counts as a new site. **Approve site** adds that site for the rest of the task. Waypoint pauses before reading an unexpected redirect. Recognized sensitive controls, form submissions, Enter, Space and back navigation require review. Site-specific controls can be hard to classify. Leave a category on **Ask** when you need to review every step. The task history distinguishes approved and automatic steps and records interruptions.

To let workers use a catalog’s search and filters, choose **Allow** for typing, dropdowns and clicking before selecting **Start workers**. Workers follow links on their reviewed starting sites by default.

## See token usage

Open **Library → Token usage** or visit `waypoint://settings/usage`. The view shows input, cached input, output, and model calls for the last 7 or 30 days. It groups calls by provider and by activity, including chat, page actions, delegated browsing, public research, routines, and meeting notes.

Choose **This chat’s usage** in the companion menu to see the selected conversation’s counts. A delegated plan, its workers, and its final report can each contribute calls. Waypoint stores the counts reported by each provider locally. Private windows skip usage logging. The provider’s account view manages plan balances and rate limits. [Codex usage events](https://learn.chatgpt.com/docs/non-interactive-mode#make-output-machine-readable)

## Save memory and skills

Open **Library → Memory** or go to `waypoint://settings/memory`. Use **All companions** for facts you want to reuse across a profile, or choose a named companion for its own notes. Edit or clear the text and choose **Save memory**. You can also select text in a companion reply and choose **Save selected text to memory** from the companion menu to review it in the editor.

Clear **Use saved memory** to leave out the saved notes when you send a request. Separate profiles have separate memory. Private windows skip both saved memory and skills.

Open **Library → Skills** or go to `waypoint://skills` to write a reusable prompt or make an editable copy of a starter. Use **Save as skill** from the companion menu to start with your draft or last request. Choose a mode and make the skill available to one named companion or all companions in the profile. Select **Use skill**, or type `/` and part of the name in the composer, to load the prompt. Review or edit it before choosing **Run workflow**. Earlier saved workflows appear in Skills.

## Open and export comparison results

Ask for a table when you want to compare items, prices, or specifications. A structured result appears below the reply. Choose **Chart** for columns with numeric values and **Table** to return to the exact values. If a conversation has several tables, use the result selector to reopen an earlier one.

Use **Open** on a row to visit its source, or **Open tabs** to open each distinct source once. In Library reports these links open in regular tabs. In delegated results, row links are limited to pages the workers actually visited. Select a column heading to sort, reverse the order, or restore the original order. **Copy CSV** and **Export CSV** in the **⋯** menu use the displayed order. **Save report** keeps the table with the reply in **Library → Reports**, and the existing Markdown and PDF exports include it.

## Pause and resume delegated work

Once Waypoint returns a delegated plan, **Tasks** in the toolbar shows its assignments and saved findings. Use **Pause workers** in the companion to stop the run and keep its progress. After reopening Waypoint, choose the saved plan under **Tasks**, then **Review saved plan** and **Start workers**. You can also review a saved plan directly from the conversation.

Before starting or resuming workers, use **Edit plan** to change the overview, starting pages, or objectives. You can also choose **Revise plan with AI**, describe the change, and review the revised assignments before selecting **Start workers**. Changing an objective or starting page restarts that worker. Renaming a worker keeps its existing findings. If you want workers to use your site sign-ins, enable that option again after revising the plan.

Use **New chat** while a delegated job is active to start a separate job. Each chat can have one active delegated run. **Tasks** shows all active runs and marks plans that need review. Use **Open run** to return to its conversation or **Pause run** to pause just that job. Results appear in the chats that started them. Closing Waypoint pauses active jobs and keeps the progress saved so far.

When **Tasks** marks a run **Needs input**, select it to see the worker’s request. You can also respond in the chat. For a question, enter the missing detail and choose **Send reply**. For a manual page step, choose **Open worker tab**, handle the step there, then choose **Continue worker**. Waypoint reads the page again after you continue. **Skip worker** leaves the other workers running.

For a proposed page action, review the control, page address, and any text or option to be entered. Choose **Approve action** to apply that step in the worker’s tab, or **Decline action** to continue without it. Waypoint checks the page again after each decision. Task history records the control and outcome. Pending control approvals are requested again if needed after a paused job resumes.

Waypoint reuses completed workers’ findings and resumes unfinished workers from saved pages when possible. A worker whose next URL included a query starts again at its approved starting page. Workers use a guest session unless you enable **Use this profile’s site sign-ins** for the resumed run.

Use **Export plan** in Task history to keep a Markdown copy. Waypoint removes the recovery entry after all workers finish and the answer is saved in the chat. Private windows skip saved-plan history.

## Use the companion on live pages

When Operate finishes, its reply appears below the step list. Waypoint asks the provider to name the page or section, report what it found or changed, and flag discrepancies or missing evidence. If the provider ends with only a bare acknowledgment, the companion marks the outcome as unverified or points you to the returned table. An empty completion note is recorded as blocked. Waypoint does not repeat the actions to get a new reply.

Use **Operate** (or **Auto**) to let the companion interact with signed-in sites step by step. Waypoint inspects standard HTML controls, ARIA widgets (`checkbox`, `switch`, `tab`, `option`, `menuitem`, `textbox`, `combobox`), date/time/number/`contenteditable` fields, open Shadow DOM roots, and same-origin iframes, while excluding password and payment fields. When the companion reaches a login wall, 2FA prompt, or CAPTCHA, it pauses with a **Your turn in the browser** card so you can sign in directly in the tab and click **Continue** to resume. For multi-page comparisons (such as checking store deals against specs) or cross-site workflows (such as pulling calendar deadlines from Moodle into Google Calendar), the companion collects structured items into the live **Collected items** card across pages and tabs, automatically builds comparison tables, offers one-click **Add to Calendar** links for Google Calendar, and exports collected events as an `.ics` file.

## Floating dashboard

Choose **Float dashboard** from the new tab, the compact dashboard beside chat, or the companion **⋯** menu. You can hide the companion and keep working in a tab. Waypoint asks the desktop to keep the separate window on top. Window managers may handle that request differently.

The window shows meeting controls, upcoming reminders, suggestions for review and agent activity. Select a run to see its details in the browser. **Hide history** leaves active work visible. Below Activity you can check off the first five open tasks, add a task with Enter or choose **Search** to find another one.

**Record** opens setup in the main window. Closing the floating dashboard leaves any recording or research running. Use **Stop and save** to finish recording. The floating dashboard is available only in regular profiles.

## Find and continue chats

Long companion replies open with excerpts from the beginning and end, plus web links from the omitted section. Choose **Show full replies** to read the whole conversation. **Copy result**, reports and follow-ups keep the full answer. Switching chats or closing Waypoint saves the expanded view and relative reading position for long replies in your regular profile. New answers and queued work take priority over a saved scroll position.

Use **New chat** in the companion to start a thread. Waypoint saves finished exchanges and drafts in the current Linux profile and reopens the most recent selection. It includes up to three recent exchanges as context when you send a follow-up. Tab and transcript attachments can be selected again after reopening a thread. In private windows, chat and drafts stay in memory.

Open **Library → Chats** or press **Ctrl+Shift+J**. Search titles, messages and drafts, filter by companion, **Unread**, or **Routines**, then select a result to preview it or choose **Open chat**. Opening an unread chat clears its unread marker automatically, and the chat actions menu offers **Mark as read / unread**, pin, rename, and confirmed deletion. Use **Archive chat** to move an inactive conversation out of the list and **Archived** to find and restore it. Separately saved reports and task history entries have their own storage.

## Settings, search engine, import, and privacy

Open **Settings** in the toolbar, press **Ctrl+,**, or visit `waypoint://settings` to search across all settings, choose a search engine (DuckDuckGo, Google, Kagi, Bing, Startpage, or a custom `%s` URL template), configure startup behavior and homepage, customize keyboard shortcuts, or import bookmarks and history from Chrome, Chromium, Brave, Vivaldi, Edge, Firefox, Netscape HTML, or JSON files (`waypoint://settings/import`).

Open **waypoint://settings/providers** (shown automatically on first launch of a fresh regular profile) or click the provider/model button in the companion composer (`waypoint://settings/models`) to choose between **OpenAI Codex** (`codex`), **Claude Code** (`claude`), **Gemini CLI** (`gemini`), and **Google Antigravity CLI** (`agy`), select profile-default or per-chat models, and set reasoning effort where supported. Each provider keeps separate model defaults, token usage attribution, and chat tags, strips cross-provider API key environment variables, never falls back silently to another provider, and asks before sharing an earlier chat’s context with a different provider. Direct HTTP API adapters remain on the roadmap.

Open **Library → Privacy** or visit `waypoint://settings/privacy` to toggle built-in ad/tracker request blocking and cosmetic element hiding, manage allowlisted hosts, add custom rules, import local EasyList filter lists, inspect profile storage usage, clear browsing data (HTTP cache, cookies, history, site permissions, and download history), run an allowlisted local profile reset, or export a redacted support log (automatically stripping URL queries, user info, home paths, tokens, cookies, messages, and memories).

Press **Ctrl+K** anywhere to open **Universal search** across open tabs, saved chats, bookmarks, history, reports, projects, skills and settings. In a regular profile, type a query to include meeting titles, notes, key points, tasks, linked calendar events, routines and agents. Open a task to mark it complete, reopen it, create a skill or view the source meeting. Full transcript search is available within Meetings.

Use `waypoint://meetings`, `waypoint://calendar`, `waypoint://routines` or `waypoint://agents` in the address bar to jump to a workspace view. The new-tab **Activity** section lists active work and the last three runs. Select an entry for its details, **Hide history** to keep only live activity, or **View all** for Task history.

While a task is running, write another message and choose **Queue follow-up**. The chat runs its queued messages in order, using the active task’s mode and the attachments selected for each message. Choose **Steer** on a queued message, or press **Ctrl+Enter** with a new draft, to stop the active task and send that message next. **Stop task** pauses the queue. Pending messages and attachment excerpts are saved with the chat in regular profiles. After reopening Waypoint, use **Run next** to continue. For a message that used a live page, choose **Edit** to review its page context before sending it again.

## Downloads

Open **Library → Downloads**, press **Ctrl+Shift+Y**, or enter `waypoint://downloads` in the address bar. In-progress transfers can be paused, resumed, or cancelled. Completed downloads offer **Open folder**. Removing a history entry keeps the downloaded file.

Open **Download settings** or enter `waypoint://settings/downloads` to change or reset the profile’s download folder and toggle **Ask where to save each file**. With the prompt off, Waypoint gives repeated filenames a numbered suffix. Changing the folder also changes where Waypoint exports reports.

The folder chooser and Save As prompt use the Linux desktop portal. Private windows always ask where to save and keep download history in memory.

## Schedule a research routine

Open **Routines** in the sidebar or Library. When the list is empty, choose a weekly browser update, a daily science briefing or a one-time comparison of note-taking apps. You can also choose **New routine** or use **Schedule as research** in the companion menu to start from a chat draft.

Edit the name, question, start delay and recurrence. If you chose **Browse without AI**, select **Set up AI** to choose a provider. The draft stays open for review. Only **Schedule** adds a new routine. Each run uses the selected provider’s allowance.

When due, Waypoint uses its public-search workers and saves the result in **Reports** and **Task history**. You can pause, resume, remove, or run a routine immediately. **Run now** keeps the next scheduled time. Waypoint runs these routines while the regular profile is open. If a scheduled time passes while it is closed, Waypoint runs the most recent missed occurrence when it next opens that profile.

Choose **Calendar** in the **All routines** filter for the next seven local dates, starting today. Dots mark days with upcoming runs. Select a day to see the schedule in time order. Repeated runs show the first time and the number of runs that day. Search narrows the list for that date. Paused routines and event-driven agents have no scheduled time on the calendar.

## Set up a proactive agent

Open **Routines → New agent** in a regular profile. Give the agent a name and a question for public web research. You can start with **After a Linux meeting** when the list is empty.

| Watch for | What Waypoint checks on this device |
| --- | --- |
| After a meeting is transcribed | The meeting title and its first successful transcript, including imported audio. |
| When I add a task | The text of a new task you enter on the dashboard. |
| When a meeting suggests a task | The text of each follow-up extracted from the first transcript. |
| 15 minutes before a calendar event | The event title when it enters the reminder window in a linked local calendar. This trigger always requires review. |

Add a phrase to narrow matches. For example, an agent watching meeting follow-ups for `Linux` could ask “Which Linux browser releases changed screen sharing this month? Link to release notes.” Matching ignores case. Leave the phrase empty to match every new event of the selected type. Dictation, repeat transcriptions and previously saved items do not trigger agents.

Select **Create agent**. By default, you can review a match from the new-tab dashboard, the compact dashboard beside chat, or **Routines → Needs review**. Check the source and saved question, then choose **Run research** or **Dismiss**. You can create a review-only agent before configuring AI. A run uses the saved question and public sources. Waypoint does not attach the task, meeting, keyword or companion instructions.

For transcript and task agents, **Run automatically** opts the agent into public research with the named provider while the profile is open. Each run uses the provider's allowance for two researchers and a final report. Each agent can start one automatic run per hour. A match during that hour or while another provider is selected waits for review. Waypoint keeps one outstanding suggestion per agent and combines further matches by keeping the first. A queued match left on restart also waits for review.

Find results in **Reports** or open the agent's **History**. Pause or edit an agent to clear its outstanding suggestion. Completing or removing a matched task or deleting the source meeting clears its suggestion too. Use **Stop routine** to interrupt research already in progress.

## Upcoming meetings

Open **Meetings → Upcoming → Choose calendar file** in a regular profile. Select a local `.ics` calendar and review the next seven days in local time. Choose **Link calendar** to remember its path for this profile or **Cancel** to discard the preview. Waypoint checks the file every minute while open. Use **Refresh** after replacing an export. An exported file reflects the source calendar as of its last export.

The new-tab, compact and floating dashboards show a reminder during the 15 minutes before a meeting. **Set up recording** copies the title into the recording dialog. You still choose audio sources and start recording yourself. **New agent** opens a draft for future calendar matches. The event title stays on this device when the agent researches its saved question. **Disconnect** forgets the link, reminders and pending calendar suggestions and keeps the original file. Clearing meeting data also disconnects the calendar.

Waypoint reads a subset of [iCalendar events and recurrence rules](https://www.rfc-editor.org/rfc/rfc5545.html#section-3.8.5.3). It supports timed single events, daily intervals and weekly series with weekday lists, exclusions, moved instances and cancellations. Use UTC, local time or a time zone recognized by the system. All-day events, unknown time zones and unsupported series such as monthly rules are skipped. The file limit is 2 MB and 5,000 event records. The preview lists up to 200 occurrences and flags skipped entries. Account sign-in and remote calendar subscriptions are still planned.

## Meeting notes and dictation

Open **Library → Meetings** to record or import audio. Choose the microphone, desktop output, or both, and start recording. Waypoint places a recording indicator in the tab strip while capture is active. You can pause, resume, stop and save, or discard the recording. Recognized Meet, Zoom and Teams pages offer a recording setup button.

The **Meetings** tab lists transcribed meetings. **Recordings** includes saved audio and interrupted captures. Search checks titles, notes and key points immediately, then scans saved meeting transcripts locally after a short pause. Select a result to highlight the first matching passage. Dictation is excluded from transcript search. An agent suggestion's **View meeting** opens its source and selects the matching phrase or extracted follow-up when present.

On the new-tab dashboard, **Tasks** collects personal reminders and suggested follow-ups. Type a task and press Enter to add it. Check an item to finish it, open **Done** to bring it back, or use **⋯ → Remove task** to dismiss it. The arrow beside a suggestion opens the source passage. Choose **⋯ → Create skill** to reuse a task. Edit the title, steps, scope and mode before saving. Cancel to leave the task and skill library untouched.

In **Meetings → Speech settings**, select a local whisper.cpp model. **Transcribe new recordings automatically** is on by default. After **Stop and save**, leave Waypoint open while it processes the recording. You can cancel transcription and retry later. Imports still require **Transcribe** and dictation goes to the chat draft.

**Key points** shows up to three short transcript excerpts, prioritizing decisions and deadlines. Choose another meeting from the list to review earlier points. Waypoint looks for common English, Finnish and Swedish phrases to suggest up to eight follow-ups per transcript. It can miss or misclassify tasks, so check the source. It never sends a request or carries out an action to create these suggestions. Repeating transcription keeps completion and dismissal choices for identical suggestions. Delete a meeting to remove its linked suggestions. Resetting meeting data also clears personal dashboard tasks.

Use **Transcribe** to convert the recording locally with whisper.cpp. Choose automatic language detection or Finnish, English, or Swedish, and enter names or technical terms if helpful. For recordings with both microphone and desktop audio, the transcript can label utterances by source. **Make notes** sends transcript text to the selected provider for a summary, decisions, and action items. The raw audio remains local. The **Attach transcript** button makes an excerpt available in a companion request, and the companion menu’s **Dictate** action puts locally transcribed microphone speech into the draft.

**Speech settings** accepts the path to a whisper.cpp GGML model. Waypoint checks for `whisper-cli` on PATH and also recognizes an app-local engine and model at `${XDG_DATA_HOME:-~/.local/share}/waypoint/speech/whisper-cli` and `${XDG_DATA_HOME:-~/.local/share}/waypoint/speech/model.bin`. Audio capture uses FFmpeg and the PipeWire PulseAudio interface, with `pactl` for source selection. [whisper.cpp](https://github.com/ggml-org/whisper.cpp) · [FFmpeg input devices](https://ffmpeg.org/ffmpeg-devices.html)

Meeting audio, transcripts, and notes are stored in the Waypoint profile. Use **Meeting options → Delete meeting** to remove those files and the meeting’s linked report. Separately copied or exported material is independent of the meeting entry.

## Keyboard shortcuts and tabs

| Shortcut | Action |
| --- | --- |
| Ctrl+L | Address bar |
| Ctrl+T / Ctrl+W | New or close tab |
| Ctrl+Shift+T | Reopen closed tab |
| Ctrl+Tab | Next tab |
| Ctrl+R | Reload |
| Ctrl+F | Find in page and show match count |
| Enter / Shift+Enter in Find | Next or previous match |
| Esc in Find | Close Find and return focus to the page |
| Ctrl+D | Toggle bookmark |
| Ctrl+J | Show or hide companion |
| Ctrl+K | Universal search |
| Ctrl+, | Open browser settings |
| Ctrl+Shift+J | Open chat history |
| Ctrl+Shift+Y | Open downloads |
| Ctrl+Shift+M | Open meetings |
| Ctrl+Shift+S | Split the current and another open tab |
| Ctrl+E | Show or hide the current chat’s pages |
| Ctrl+Shift+E | Widen the current chat’s pages |

Delegated workers follow links on the approved origin. Both **Operate** and delegated workers can use standard browser controls according to **Permissions**. Embedded frames, some custom widgets, and protected inputs may require manual interaction. Operate supports up to 30 steps per task.

Right-click a tab or open **Tab options** to pin, unpin, or move a tab. Pinned pages stay at the start of the strip. Waypoint saves the order and pins in the profile and restores them on launch. **Ctrl+Shift+T** restores the last closed tab with its pin.

Choose **New tab group…** from **Tab options** to name a group and choose its color. Drag tabs onto the group label to add them. Drag onto an ungrouped tab to move a member out, or use **Remove tab from group**. Click the label to collapse or expand the group. Right-click it to edit the name or color or ungroup its tabs. Groups and their collapsed state are saved in the regular profile.

Open **Chat** in the top toolbar for a full-window conversation. Drag an unpinned regular tab into **Chat pages**, or choose **Move tab to current chat** from the tab menu. Use **Add page** to start a new page in the conversation. To return a page, drag it back into the regular strip or choose **Return page to tabs**. Moving a page preserves the live tab, including its browsing history and in-page state. Waypoint restores chat page addresses with the conversation in the same profile.

Select a chat page to view it beside the conversation. **Ctrl+E** hides or shows the chat’s pages. **Ctrl+Shift+E** gives the pages the full window or brings the companion back alongside them. Split view can show two pages from the same chat. Approved navigation in the chat workspace opens pages in that conversation. Only visible pages enter the automatic page context. Use **Sources** if you want to attach an excerpt explicitly.

## Verification

Run `bin/test` for the native application tests, including a real Chromium-engine page and a deterministic Codex fixture. It exercises tab navigation, typing, selecting a dropdown option, clicking, observing the resulting change, switching tabs, split view, closed-tab reopening, parallel research synthesis, synthetic audio capture and dictation, meeting import, transcript and report deletion, a persisted routine that pauses, resumes and saves once, and two concurrent browser workers following live product-page links in separate tabs. The real Codex account was checked separately with a page-context request. The live delegated test also passed with two localhost item pages and the signed-in Codex CLI. Run the opt-in check with `WAYPOINT_LIVE_DELEGATION=1 QT_QPA_PLATFORM=offscreen build/waypoint_tests windowLoadsAndAnswersTheKeyboard`.

The same native-window test covers chat restoration, search, archive and resume. Set `WAYPOINT_LIVE_CHAT=1` to check a follow-up in the restored thread through signed-in Codex, or `WAYPOINT_LIVE_SOURCES=1` to check an answer grounded in two local page attachments.

Set `WAYPOINT_LIVE_CHAT_PAGES=1` to send two visible pages from the same chat to signed-in Codex and check the response against the local fixture pages.

Set `WAYPOINT_LIVE_MEMORY=1` to check a signed-in Codex reply against synthetic profile and companion notes after the browser reopens the profile.

Set `WAYPOINT_LIVE_WORKER_CONTROLS=1` to exercise approved search, filter and button actions on a local catalog with signed-in Codex.

Set `WAYPOINT_LIVE_PLAN_REVISION=1` to first revise the delegated plan through signed-in Codex, then run the same catalog workflow after approving it.

Set `WAYPOINT_LIVE_MENTIONS=1` to check a signed-in Codex answer that uses a mentioned tab and a mentioned chat while a different tab stays open.

Set `WAYPOINT_LIVE_AUTO=1` to verify that the default composer chooses a delegated plan and returns prices and source links after approval on an authenticated local catalog fixture.

Set `WAYPOINT_LIVE_TOKEN_USAGE=1` to check the token counts reported for that signed-in plan, its workers, and its synthesis.

Set `WAYPOINT_LIVE_AUTONOMY=1` to verify that a signed-in worker types a query and chooses a filter automatically, then waits for approval before clicking the results button on the catalog fixture.

The earlier extension prototype has a separate bridge test. Run `node tests/chromium_workflow.mjs` after building on Linux. On the Mac development host with the `waypoint-build` container running, use `just test-bridge`. Node runs on the host and the Linux bridge reads a temporary synthetic CLI from the existing project mount. Run this separately from other builds and tests. The launcher and native workflow use the standalone application.

[Feature matrix](feature-matrix.md)
