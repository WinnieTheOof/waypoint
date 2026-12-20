# Workspace continuity roadmap

Reviewed 19 December 2026 against Strawberry’s public documentation and the Waypoint source. The comparison covers documented behavior. No Strawberry installation, account or live provider was used.

## Try it now

1. Open a regular new tab. Add a task and choose **Context → Edit profile notes**. Write down the project goal or a preference under **All companions**, then save.
2. Return to the new tab and open **Context**. The path at the top points to `waypoint-context.md` in the active profile. It is a generated UTF-8 document. Make edits through Waypoint. Copy it elsewhere before editing a copy by hand.
3. Choose **Tasks**, **Projects**, **Profile notes** and **Meeting points** in **Context**. Unchecking meeting points also hides meeting titles on tasks. The task text can still contain meeting details. Check the preview, then choose **Attach to chat**. Waypoint replaces saved memory for that message with the reviewed excerpt. Other attachments, visible pages, prior conversation and companion instructions still follow their own settings. The checkboxes keep their state until you close the window. A change to the context or selection removes a pending draft attachment. Queued messages retain the snapshot you queued.
4. Pin a conversation in Chats to bring it to the top of **Continue chatting**. The four slots show pins first, then recent chats. Archiving removes a chat from the dashboard.
5. In **Research routines**, combine a word from the name, question or companion with **Active**, **Paused** or **Past**. The filters only change the view.
6. Choose **Edit** on a routine to change its name, question or repeat interval. Clear **Keep the scheduled time** to choose a new delay and review the local run time. Paused routines stay paused. A completed one-time routine stays inactive unless you clear **Leave unscheduled**. If a run changes the schedule while the editor is open, close it and reopen the current routine before saving.
7. Select **History** on a routine to see its entries among the profile’s 60 most recent tasks. Choose a run to read its original question and result in **Task history**. Successful runs also link to a conversation. Renaming a routine does not break this link. Older entries without a routine ID remain in the general history.
8. The scheduler copies the current companion name and instructions at creation. Changing the active companion later leaves the routine alone. The provider, model and reasoning settings are selected when each run begins. Changing them during research takes effect on the next run. An interrupted run appears once after restart. A scheduled occurrence advances before launch and is never automatically replayed.

### What the file contains

`WorkspaceContext` rebuilds the document from profile notes, open tasks, project names and descriptions, key points from up to five recent meetings, and completed tasks. Tasks extracted from a meeting carry its title. The file excludes full transcripts, dictation, individual companion notes, chat text, project links and browsing history. Meeting excerpts can still contain sensitive information.

Waypoint writes the file atomically with owner-only permissions. It skips private windows. The file retains every task. The preview shares 12,000 characters across the selected sections, fits short sections first and uses line breaks where possible. Clearing a source updates the file. Clearing the last source removes it. A failed write is shown in the preview and an older file may remain. The document reflects current state and cannot restore deleted records. No task is executed on its own.

## Comparison and implementation order

| Reference | In Waypoint now | Next change and acceptance test |
| --- | --- | --- |
| [Strawberry’s guide to companion memory](https://strawberrybrowser.com/blog/getting-started-with-strawberry) describes editable Markdown and separate companion memories. | Profile and companion notes are editable in Memory. The profile document has a section picker and a bounded preview. | **1. Implemented.** Verify on desktop that previewing or cancelling leaves the file intact and the next ordinary message uses the original memory preference. |
| [Routine controls and history](https://docs.strawberrybrowser.com/knowledge/routines) include editing, companion filters and run details. | Search and status filters now complement the existing scheduler. Successful runs link to chats and reports. The general run journal includes failures. | **2. Implemented.** In-place edits retain the routine ID and pause state. Verify the local next-run preview across a daylight saving transition and cancellation on a small display. |
| [Routine history and events](https://docs.strawberrybrowser.com/knowledge/routines) also cover event triggers. | The scheduler supports manual and timed research while the browser is open. It stores a copy of instructions. | **3. Implemented.** Routine history groups successful, failed, stopped and interrupted attempts by ID. Test opening and continuing a saved run in a narrow split. Verify a same-name routine stays separate after restart. Defer external events until there is a connector and explicit consent. |
| [Strawberry 1.1](https://strawberrybrowser.com/updates/strawberry-1-1) puts pinned chats ahead of recent ones in its menu and shows the current page in the composer. | Waypoint now offers pinned and recent chats on new tabs. Its page checkbox controls page context. | **4. Make page sharing visible.** Show the selected page title beside the composer with a remove action. Test tab switches, split view and a queued request. A removed page must stay out of the request. |
| [Strawberry 1.1](https://strawberrybrowser.com/updates/strawberry-1-1) describes compact chat results with access to the transcript. | Waypoint has a side conversation, reports and a compact recording panel. | **5. Collapse long results.** Keep the conclusion, sources and pending approvals visible. Verify keyboard expansion, copied full text and restored scroll position after reopening a chat. |

Before adding automatic sharing, test the manual flow on a ThinkPad and an Apple silicon Mac with a throwaway profile. Use fictional names and verify a second profile and a private window display none of the first profile’s data.
