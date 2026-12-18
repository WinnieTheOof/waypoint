# Waypoint for macOS

**Proposed on 2026-12-18 · Planning only · Linux remains the shipping target**

The first useful Mac build should open from Finder on Apple silicon, let someone browse without configuring AI, and bring their tabs back after a restart. Start with one window per profile and the existing Qt Quick UI. Keep browser behavior, settings, page scripts and companion logic shared. Add small platform implementations where Waypoint talks to the desktop.

## When to shift focus

- [ ] **While Linux is the priority**, keep the Arch build green, run [desktop cases 8 and 9](manual-tests.md) on the ThinkPad and record unresolved failures. Before starting the port, tag or record a known-good Linux commit for comparison. Track live provider checks and security review separately.
- [ ] **First Mac milestone** is a local Apple silicon build. Pick an exact Qt kit with WebEngine, Xcode version and minimum macOS version together using the [Qt compatibility table](https://doc.qt.io/qt-6/macos.html). Record the combination actually tested. Keep the project's Qt 6.9 minimum unless a build demonstrates a need to change it.
- [ ] **Public beta** requires everyday browsing, Mac desktop integration, optional companion support and a tested distribution package. Meeting recording can follow independently. Defer Intel support until there is demand and a machine to test it on.

## 1. Get a browser running from Finder

These are the first three proposed pull requests, in order. Each should leave Linux buildable.

| Change | Implementation | Evidence to collect |
| --- | --- | --- |
| 1. Separate the Linux file picker | In `src/main.cpp`, construct both the attachment and download pickers through a factory returning the existing [FilePicker](../src/filepicker.h) interface. Keep the Linux portal implementation. In [CMake](../CMakeLists.txt), exclude both portal source and header from the shared glob before adding them to the Linux target. Scope Qt DBus discovery, linking and the portal test to Linux. | Run the complete Linux suite including `waypoint_portal_test`. Reuse [TestFilePicker](../tests/waypoint_tests.cpp) and the [portal tests](../tests/portal_tests.cpp). Cover select, cancel, failure and closing a window with a pending picker. |
| 2. Add a Mac application target | Build `waypoint` as a macOS bundle named `Waypoint.app` with a stable bundle ID and icon. Use [Qt Quick Dialogs](https://doc.qt.io/qt-6/qtquickdialogs-index.html) for open, folder and save panels behind the same picker interface. Preserve multiple selection and suggested filenames. Keep the Linux desktop files, legacy `waypoint-native` bridge and Arch packaging out of the Mac bundle. | Configure in a separate build directory with arm64 Qt. Launch a real WebEngine tab and complete a download. Confirm cancellation leaves no pending request. |
| 3. Make the bundle portable | Stage Qt frameworks, QML imports, the Cocoa and SQLite plugins, WebEngine helper, locales, resources and architecture-specific snapshot. Start with [macdeployqt and Qt's WebEngine deployment guide](https://doc.qt.io/qt-6/qtwebengine-deploying.html). Use CMake directly because `bin/build` assumes `nproc`. | Move the app outside the build tree. Launch from Finder without a development shell. Load an HTTP fixture on localhost, then an HTTPS page. Find text, split tabs, bookmark, quit and relaunch. Check that the helper exits cleanly. |

**Stop here if the browser cannot run on its own.** Record the failing kit, missing component or launch error before investing in menus or provider features.

## 2. Make it feel like a Mac browser

- [ ] **Links and windows.** Today `src/main.cpp` passes command-line addresses to `Main.qml` and locks each regular profile. Register HTTP and HTTPS with [bundle URL types](https://developer.apple.com/documentation/bundleresources/information-property-list/cfbundleurltypes). Queue [QFileOpenEvent](https://doc.qt.io/qt-6/qfileopenevent.html) URLs until session restore finishes. Open each external link once in the default regular profile, including when a private window is active. Test cold launch, running app, last-window close, Dock reopen and Quit. Replace `xdg-settings` in the Mac UI with [System Settings instructions](https://support.apple.com/en-us/102362).
- [ ] **Menus and keys.** Wire the menu bar and shortcuts to the same actions. Keep portable shortcut strings in `browsersettings.cpp` and use native labels for display. [Qt maps Ctrl to Command](https://doc.qt.io/qt-6/qkeysequence.html). Check ⌘L, ⌘T, ⌘W, ⌘⇧T, ⌘F, ⌘, and ⌘Q, plus physical Control-Tab and trackpad navigation. Verify that editing keys reach web forms.
- [ ] **Profiles and imports.** Compare `QStandardPaths` profile data with WebEngine storage and cache locations before testing restore and reset. Verify two named profiles, names differing only in case, and private browsing across restarts. Add Mac fixture directories for Chromium and Firefox to `browserimport.cpp` alongside the existing Linux roots. Start with exported HTML for Safari bookmarks.
- [ ] **Appearance.** Use system appearance and locale on Mac in `theme.cpp` and `translator.cpp`. Retain Linux's Omarchy and Hyprland integration. Check light and dark modes, Retina scaling, a narrow split view, keyboard focus and VoiceOver.

**Exit check** — Use the app for a session from Finder, including opening a link from another app, switching profiles, importing bookmarks and saving a download. Relaunch and verify the expected history, tabs and profile boundaries.

## 3. Bring over the companion and media

- [ ] **Companion.** Share executable discovery between `agentprovider.cpp`, `backend.cpp` and `codexcatalog.cpp`. Test a minimal Finder environment and an explicit executable path containing spaces. Use fake CLIs for all four providers to check discovery, switching, streamed replies, cancellation and missing-tool messages. Keep provider setup optional. Record live checks separately when scheduled.
- [ ] **Documents.** Test drag and drop, file attachments, saved reports, CSV and PDF export. Explain unavailable PDF text extraction when `pdftotext` is missing. Verify that unrelated browsing still works.
- [ ] **Web calls.** Test camera, microphone and screen sharing independently of meeting recording. Check both site prompts and macOS permission decisions, including denial, revocation, Stop sharing and a silent background tab. Hide unsupported controls until verified.
- [ ] **Later recording milestone.** Isolate `pactl` and FFmpeg Pulse input in `meetings.cpp`. Keep file import, transcripts and notes separate from capture. Prototype microphone input first, then evaluate [ScreenCaptureKit](https://developer.apple.com/documentation/screencapturekit) for system audio. Check pause, resume, device loss, sleep and interrupted recordings before enabling capture.

## 4. Qualify a direct-download beta

[Qt WebEngine rules out the Mac App Store](https://doc.qt.io/qt-6/qtwebengine-platform-notes.html#mac-app-store-compatibility). Plan for a signed, notarized DMG distributed directly.

- [ ] Keep the existing Arch job in [test.yml](../.github/workflows/test.yml). Run Mac checks locally first. Separate Linux fixtures for the portal, Hyprland, XDG defaults and Pulse from shared tests. Add equivalent Mac coverage and report skips explicitly. Keep a windowed WebEngine smoke test alongside CTest.
- [ ] Check the helper's signing entitlements against the selected Qt kit. Include camera and microphone usage descriptions for supported features. Sign nested code and the app with Developer ID, then [notarize](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution) and staple the distribution. Include [Qt and Chromium notices](https://doc.qt.io/qt-6/qtwebengine-licensing.html).
- [ ] Install the downloaded package on a clean Mac without Qt, Homebrew or provider CLIs. Test the oldest supported and current macOS releases. Repeat the Finder smoke test, upgrade with a disposable profile, and verify recovery from a failed update.
- [ ] Before publication, record the release owner, WebEngine update process, known limitations, security review outcome and a way to report bugs. Publish only the features verified on the packaged build.

Record each milestone in the [development log](../DEVELOPMENT_LOG.md) with the commit, hardware, macOS, Qt kit, Xcode, packaging state, checks run and outstanding failures. Keep the [feature matrix](feature-matrix.md) explicit about which platform each result covers.
