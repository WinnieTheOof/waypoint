# Waypoint and Strawberry on Mac

On 21 December 2026 I compared Strawberry 1.1.3 with Waypoint’s Apple silicon preview on macOS 26.5.2. The walkthrough covered Strawberry’s new tab, sidebar, Routines, Meetings and Skills. It covered Waypoint’s new tab, companion and address field with a disposable profile. The native Waypoint test uses sample chats, tabs, reports, meetings and tasks.

| Workflow | Strawberry observation | Change in Waypoint |
| --- | --- | --- |
| Find something | The sidebar puts search, chat history and feature shortcuts above separate chats and tabs. | A collapsible sidebar links to search, new tab, chat history, routines, skills, meetings and settings. It shows up to five recent chats and the available tabs. Private windows omit it. |
| Start work | The composer is central to a new tab. Mode and context controls sit near the draft. | With the companion closed, switch between Chat and Web on the dashboard. Open chat moves the draft into the companion for review before sending. Tasks, key points and the meeting controls stay on the page. |
| Use a small window | Strawberry keeps an address field visible. Some shortcuts crowd each other at small widths. The earlier Waypoint preview could give the address field zero width and clip Send. | Below 1,150 points, the sidebar opens as a drawer. The toolbar uses compact buttons where space is tight. The address field reserves space even beside the companion. |
| Find automation | Strawberry offers a calendar, filters, creation, suggestions and a short explanation for an empty list. | Routines opens directly from the sidebar. Waypoint retains its existing filters, editor and history. |
| Find a meeting | A search field sits alongside Meetings and Recordings tabs. The empty view explains what is stored. | Search titles, notes and key points locally. A link from the dashboard clears the search to reveal the requested meeting. |
| Learn Skills | An empty library offers creation, starter kits and ready-made skills. | An empty library opens on Waypoint’s own starter skills. Each can be reviewed and copied before use. |

## Unified workspace on Linux and macOS

Linux and macOS now share the same branch and repository (`dev/browser-usability-fixes`, and `main` once consolidated). The [comparison and launch instructions](workspace-comparison.md) cover the shared workspace changes, bringing over the sidebar, new-tab draft, meeting search, starter skills and compact layout while retaining Linux provider switching, session recovery and desktop audio controls alongside the Mac native file panels and AVFoundation microphone input.

## Next comparison

1. Check whether a new user can find an existing transcript and turn a task into a reusable workflow. Try long titles and imported audio on a small laptop.
2. Try a short introduction and sample routines in the empty Routines view. Keep scheduling behind explicit confirmation.
3. Check keyboard navigation, long translated labels, light themes and trackpad scrolling at the sizes in the [Mac checklist](mac-checks.md).
