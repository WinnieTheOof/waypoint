# Strawberry and Waypoint on Linux

The 21 December 2026 walkthrough of Strawberry 1.1.3 on Mac showed how easily a user can move between a tab, a chat and a meeting. Waypoint now puts those destinations together and keeps tasks and meeting notes on the new tab.

| Strawberry observation | What to try in Waypoint |
| --- | --- |
| Chats, tabs and shortcuts share a sidebar. | Use the sidebar to search, resume a chat or open Routines, Skills and Meetings. At narrow widths, use the menu button to open the drawer. |
| A new tab starts with a composer. | Close the companion, type in **Chat**, switch to **Web** and back, then choose **Open chat**. The draft stays unsent for review. |
| Routines suggests starting points. | In a regular profile with no routines, edit a timed example or a meeting agent. Cancel to keep the list empty. Use **Calendar** for timed runs and **Needs review** for agent suggestions. |
| Meetings separates transcribed meetings from recordings. | Find a meeting by title, notes, key points or a phrase in its transcript. Play or recover audio in **Recordings**. Link a local calendar in **Upcoming**. |
| Skills offers starter kits. | An empty Skills library opens on examples you can review and copy. On a dashboard task choose **⋯ → Create skill** to start with your own example. |

## Try it on Linux

Choose [Float dashboard](setup.md#floating-dashboard) on a new tab, hide the companion and switch tabs. Check a task off in the floating window, then open a recent run to see its details in the main window.

From a clean Linux checkout with the [build dependencies](setup.md), run the following. All shared changes are on the Linux development branch.

```sh
git fetch origin
git switch dev/browser-usability-fixes
git pull --ff-only origin dev/browser-usability-fixes
bin/build
./build/waypoint --profile workspace-review
```

The Linux software-rendered previews showed the address field, provider switcher and Send button together at 720 pixels. At 1,280 pixels the sidebar docked beside the dashboard and **Open chat** used the theme accent. Private windows should omit the sidebar. Keyboard focus, trackpad scrolling and fractional scaling still need a real desktop check.
