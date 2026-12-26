# Mac hands-on checklist

Updated 2026-12-21 · `dev/macos-preview` · Apple silicon preview `8bb5313`

Tick a box only after trying it in a logged-in Mac session. Record the commit, machine, macOS version and what happened. Keep permission prompts and microphone tests for the owner. Use test data and a new preview profile.

## Already checked by automation

On `8bb5313`, the native window fixture passed after exercising the compact toolbar, drawer, docked sidebar, draft switching, starter skills and meeting search. The browser polish and offline provider suites passed. Synthetic WAV recovery and audio import passed with a test-only FFmpeg and simulated transcription and notes. Microphone access and speech accuracy remain unchecked. The [Mac walkthrough](mac-ux-review.md) records the UX changes.

The `b063279` preview passed local signature verification, the browser polish suite and targeted queue, scheduler and language checks. Simulated providers exercised a change of provider during research, failure and cancellation. The Linux browser fixture checked that clearing page sharing excludes the visible addresses from drafts. The page titles still need checking in a native Mac window.

The `ebc9370` preview passed local signature verification, the provider suite and translation catalog checks. Simulated Antigravity, Claude, Codex and Gemini each handled three browser turns in a single process. See the [later synthetic form results](operate-sessions.md#apple-silicon-on-21-december-2026) for live timing and caching observations.

The `9561443` preview passed signature verification, the browser polish suite and targeted catalog, recording recovery and scheduler tests. A simulated provider ran the scheduled research checks. The Linux app fixture also checked that excluded profile notes were absent from the message and that the next message used the saved-memory setting again.

The `51d7cd3` preview passed the local signature check, catalog checks and browser polish suite. Temporary profiles exercised Markdown updates, removal, write failures, private mode, bounded previews and routine filters. The offscreen Qt fixtures used sample data.

The `10db287` preview passed local signature verification. Tests used a synthetic WAV file and a stand-in for whisper.cpp to verify Finnish and Swedish follow-ups, repeat transcription, dismissal and reset. The browser polish suite passed. Speech accuracy, real capture and Finder launch still need checking.

On Apple silicon with macOS 26.5.2, Qt 6.11.3 and Xcode 26.6, the `59d9937` preview passed local signature verification. Tests with simulated provider tools covered profile persistence, private window isolation, missing tools and resuming scheduled research. Finder launch and first-run interaction still need a hands-on check.

The earlier `1db35ba` preview passed loopback page rendering, a JavaScript callback, screenshot capture and clean shutdown. Simulated pause, resume and save passed. A synthetic WAV file verified recovery without microphone access. None of these checks establish how a real call sounds.

## First pass at the Mac

Use the app printed by [bin/mac-preview](../bin/mac-preview). Start with launch, browsing and the dashboard. Use an isolated profile for microphone checks.

- [ ] **Launch and close.** Open Waypoint.app in Finder. Check the Dock icon and window. Choose **Browse without AI**, quit with ⌘Q and reopen the same profile. Confirm the provider picker stays closed and no profile lock remains.
- [ ] **Browse and restore.** Open a real page, use ⌘T, ⌘L, ⌘F, ⌘W and ⌘⇧T, split two pages, bookmark one, then quit and reopen. Check trackpad scrolling, text selection and links in a web form.
- [ ] **Sidebar and draft.** At 720 points wide, open the drawer and choose Routines, then return to the tab. Check the URL field and Send beside the companion. At 1,280 points, hide the companion and use the sidebar. Type in Chat, switch to Web and back, then choose Open chat. Confirm the same draft is ready for review without sending. Check that private windows omit the sidebar.
- [ ] **Meeting search and starter skills.** Filter sample meetings by title, notes and key points. Try an unmatched term and open a meeting from the dashboard. With no saved skills, review a starter and save a copy. Reopen Skills and confirm the saved list opens first.
- [ ] **Dashboard.** Start on a new tab. Check recent notes, reports and browsing links with empty and populated profiles. Try a narrow split, Retina scaling and fullscreen. Private tabs should show no saved items.
- [ ] **Context.** Add a task and a profile note. Open Context, copy the file path with ⌘C, and inspect it in Finder. Complete the task, reopen the profile and check the Markdown. Keep companion-only notes, a second profile and a private window separate.
- [ ] **Review before sharing.** Attach the preview to a draft without sending. Change a task, check that the attachment disappears and the draft survives, then reopen Context. In a disposable profile, reset meetings and confirm only the remaining profile notes are present.
- [ ] **Continue chatting.** Pin two chats, archive one and reopen a chat from the new tab. Verify keyboard focus and the previous draft.
- [ ] **Choose context.** In Context select tasks alone, inspect the preview, attach without sending and remove the attachment. Check that the saved-memory switch returns to its original setting and the local Markdown still includes all sections.
- [ ] **Edit routine.** On a paused test routine due tomorrow, change only its name, then change its time. Relaunch and check both edits and the paused state. Verify Cancel and Save at the smallest window size. Keep completed routines unscheduled and remove the test routine before it runs.
- [ ] **Page sharing.** Put two disposable web pages beside the companion. Check that the Sharing row follows the page titles, including at a narrow width. Use ×, switch tabs and verify the selection stays off. Choose Operate and check that it names only the active page. Leave the draft unsent.
- [ ] **Routine history.** Give two test routines the same name and schedule them well in the future. Search by companion, rename one and check its History. Verify separate lists and keyboard access. During a later provider session check that selecting a run opens its original question and result and that Continue chat respects archived and deleted chats.
- [ ] **Routine filters.** Use sample routines scheduled well in the future. Search by question, filter paused items and clear filters. Try the narrowest split, then remove the sample routines before they run.
- [ ] **Chat panel.** Show and hide the compact dashboard. Change tabs, send no requests, and verify a draft survives. Check that the input and chat scroll area remain usable on a small display.
- [ ] **File panels.** Open multiple attachments, cancel and retry, choose a download directory and save a file with spaces in the name. Check that a cancelled or closed dialog never completes the next request.
- [ ] **Microphone.** With consent, start a short test in a quiet room. Verify the system prompt appears only on request. Check denial and retry through System Settings. Confirm the system input indicator, recording timer and meeting title agree. System audio is outside this preview.
- [ ] **Record while browsing.** Switch tabs with chat open, collapse and reopen the dashboard, pause and resume, stop and save, then play the result. Check that the timer stops while paused. Test discard separately. Verify closing during recording brings up the controls.
- [ ] **Interruptions.** Sleep and wake, disconnect a headset and change the default input. Confirm that a failed capture is reported and no stale recording badge remains.
- [ ] **Automatic transcription.** In Speech settings, choose a local model. With consent, record a decision and a specific commitment, then stop and save. Check the transcription status while browsing. Verify the dashboard shows short points and a linked task without opening a provider. Test cancellation, manual retry and the automatic transcription switch.
- [ ] **Task list.** Add a personal reminder. Complete, reopen and dismiss a suggestion. Relaunch the app and check those choices. Delete a test meeting and confirm only its tasks disappear. Verify that a private window shows none of these items.
- [ ] **Meeting notes.** Open a saved summary from a new tab, select its transcript, then open a second item. Check that the selected meeting and displayed notes agree. Try drag and drop and verify the missing-tool messages if FFmpeg or whisper.cpp are absent.
- [ ] **Codex configuration.** With a local configuration present, select Codex in the provider dialog. Verify the reuse option starts off, cancellation leaves it unchanged and private windows hide it. Confirm the choice survives relaunch in the same profile.
- [ ] **Operate timing with the owner.** The [synthetic form](operate-sessions.md#opt-in-synthetic-form) passed with Codex and Antigravity. Investigate the Claude Code timeout before another approved live run. For interactive checks follow the [timing check](operate-sessions.md#timing-check-for-a-later-desktop-pass) for each signed-in CLI. Check cancellation while waiting for approval, two-minute expiry, fresh tasks and private mode. Record fallback or reuse with Codex defaults. Only try the opt-in with a trusted configuration.
- [ ] **Provider discovery.** Compare installed CLI detection from Finder and Terminal. Open **Companion → Set up AI**, try **Re-check CLIs** and cancel. Check draft preservation with a test message. Leave real requests for the separate live provider session.

## Before asking friends for feedback

- [ ] Open a copied, signed and notarized build on another Apple silicon Mac without the Qt SDK or developer tools. Check first launch, web rendering, quit, reopen and upgrade using a disposable profile.
- [ ] Confirm the OS support range and list any unavailable features alongside the feedback build.

## Run log

Keep one row per attempt so that fixes can be retested on the same machine. Automated results are tracked in the [development log](../DEVELOPMENT_LOG.md).

| Date | Commit | Machine and macOS | Check | Result and follow-up |
| --- | --- | --- | --- | --- |
| 2026-12-21 | `b063279` | Apple silicon, 26.5.2 | Desktop, disposable profile | Launched the local bundle, opened a tab with ⌘T and focused the address field with ⌘L. At 720 points the address field lost its width and the Send button clipped. See the [walkthrough](mac-ux-review.md). |
| 2026-12-21 | `8bb5313` | Apple silicon, 26.5.2 | Native automation and visual inspection | Confirmed address, Send and transcript at 720 points and docked sidebar and composer at 1,280. The ad-hoc signed bundle passed local rendering and clean exit. Finder launch and another Mac remain open. |
