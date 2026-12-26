# Waypoint for macOS

**Apple silicon developer preview · Updated 2026-12-27**

macOS and Linux now share the same branch and repository (`dev/browser-usability-fixes`, and `main` once consolidated), rather than a separate `dev/macos-preview` branch. The Mac build uses native file panels and AVFoundation for default microphone input, while Linux retains the desktop portal and PulseAudio recording. The [Mac hands-on checklist](mac-checks.md) tracks outstanding interactive checks, including permission prompts, live recording and Finder behavior.

## 1. Run a local preview

Tested on arm64 macOS 26.5.2 with Xcode 26.6, CMake 4.5.1 and Qt 6.11.3. This is one verified configuration. The minimum OS and Intel support are undecided. See the [Qt compatibility table](https://doc.qt.io/qt-6/macos.html) when selecting another kit.

Use a native Qt kit with WebEngine, WebChannel, Positioning, Shader Tools and SVG. Set `QT_ROOT` to the kit directory containing `bin/macdeployqt`. If starting with an empty build directory, the following commands reproduce the local setup.

```sh
python3.13 -m venv build/mac-tools/venv
build/mac-tools/venv/bin/python -m pip install aqtinstall==3.3.0
(cd build/mac-tools && venv/bin/aqt install-qt mac desktop 6.11.3 clang_64 --timeout 30 -m qtwebengine qtwebchannel qtpositioning qtshadertools)
bin/mac-preview
```

The script uses `build/mac-tools/6.11.3/macos` by default. It leaves the Linux build untouched and prints a fresh path under `build/preview.*/Waypoint.app`. Open that bundle in Finder or pass its path to `python3 tests/mac_preview.py` for a private-window test using a local page. The script signs the app ad hoc for local development. Do not distribute this build as a public beta.

| Area | Verified | Remaining |
| --- | --- | --- |
| App bundle | Built for arm64. Verified nested signatures, local HTTP rendering and JavaScript, window capture and clean exit with a minimal environment. | Check Finder launch, HTTPS browsing, profiles, restart and another machine without a Qt kit. |
| File pickers | The shared picker factory builds both the Linux portal and AppKit backends on their respective platforms. | Verify native multi-select, folder selection, save, cancel and retry. |
| Dashboard | Automated tests cover compact controls, the timer, saved reports, meeting notes and private-window visibility. | Check the recording panel during browsing on Mac hardware. |
| Audio | A synthetic WAV test covers recovery and rejecting an empty recording. | Test microphone authorization and live capture. System audio is unavailable. Audio import still needs FFmpeg. Transcription requires a local speech engine and model. |

Keep the Arch job green and record Linux [desktop cases 8 and 9](manual-tests.md) separately. Neither live provider testing nor security review is part of the preview smoke test.

## 2. Make it feel like a Mac browser

- [x] **Links and default-browser guidance.** Registered HTTP and HTTPS with [bundle URL types](https://developer.apple.com/documentation/bundleresources/information-property-list/cfbundleurltypes), queued [QFileOpenEvent](https://doc.qt.io/qt-6/qfileopenevent.html) URLs until session restore finishes (forwarding from private/named processes to the regular profile), and replaced `xdg-settings` in the Mac UI with [System Settings instructions](https://support.apple.com/en-us/102362).
- [ ] **Interactive link & window checks.** Test cold launch, running app, last-window close, Dock reopen and Quit from Finder and external apps.
- [ ] **Menus and keys.** Wire the menu bar and shortcuts to the same actions. Keep portable shortcut strings in `browsersettings.cpp` and use native labels for display. [Qt maps Ctrl to Command](https://doc.qt.io/qt-6/qkeysequence.html). Check ⌘L, ⌘T, ⌘W, ⌘⇧T, ⌘F, ⌘, and ⌘Q, plus physical Control-Tab and trackpad navigation. Verify that editing keys reach web forms.
- [x] **Browser imports.** Added Mac fixture directories for Chromium-family browsers and Firefox to `browserimport.cpp` alongside the existing Linux roots, plus exported HTML import for Safari bookmarks.
- [ ] **Profile storage & restore checks.** Compare `QStandardPaths` profile data with WebEngine storage and cache locations before testing restore and reset. Verify two named profiles, names differing only in case, and private browsing across restarts.
- [x] **Appearance and locale.** Wired system appearance and locale on Mac in `theme.cpp` and `translator.cpp` while retaining Linux's Omarchy and Hyprland integration.
- [ ] **Interactive appearance & accessibility checks.** Check live light and dark mode transitions, Retina scaling, a narrow split view, keyboard focus and VoiceOver.

**Exit check** — Use the app for a session from Finder, including opening a link from another app, switching profiles, importing bookmarks and saving a download. Relaunch and verify the expected history, tabs and profile boundaries.

## 3. Bring over the companion and media

- [x] **Shared Finder-safe CLI discovery.** Shared executable discovery between `agentprovider.cpp`, `backend.cpp` and `codexcatalog.cpp` for minimal Finder `PATH` environments.
- [ ] **Companion interactive & fake-CLI matrix.** Test a minimal Finder environment and an explicit executable path containing spaces. Use fake CLIs for all four providers to check discovery, switching, streamed replies, cancellation and missing-tool messages. Keep provider setup optional. Record live checks separately when scheduled.
- [ ] **Documents.** Test drag and drop, file attachments, saved reports, CSV and PDF export. Explain unavailable PDF text extraction when `pdftotext` is missing. Verify that unrelated browsing still works.
- [ ] **Web calls.** Test camera, microphone and screen sharing independently of meeting recording. Check both site prompts and macOS permission decisions, including denial, revocation, Stop sharing and a silent background tab. Hide unsupported controls until verified.
- [ ] **Recording.** Verify the AVFoundation microphone implementation, then evaluate [ScreenCaptureKit](https://developer.apple.com/documentation/screencapturekit) for system audio. Check pause, resume, device loss, sleep and interrupted recordings before enabling capture.

## 4. Qualify a direct-download beta

[Qt WebEngine rules out the Mac App Store](https://doc.qt.io/qt-6/qtwebengine-platform-notes.html#mac-app-store-compatibility). Plan for a signed, notarized DMG distributed directly.

- [ ] Keep the existing Arch job in [test.yml](../.github/workflows/test.yml). Run Mac checks locally first. Separate Linux fixtures for the portal, Hyprland, XDG defaults and Pulse from shared tests. Add equivalent Mac coverage and report skips explicitly. Keep a windowed WebEngine smoke test alongside CTest.
- [ ] Check the helper's signing entitlements against the selected Qt kit. Include camera and microphone usage descriptions for supported features. Sign nested code and the app with Developer ID, then [notarize](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution) and staple the distribution. Include [Qt and Chromium notices](https://doc.qt.io/qt-6/qtwebengine-licensing.html).
- [ ] Install the downloaded package on a clean Mac without Qt, Homebrew or provider CLIs. Test the oldest supported and current macOS releases. Repeat the Finder smoke test, upgrade with a disposable profile, and verify recovery from a failed update.
- [ ] Before publication, record the release owner, WebEngine update process, known limitations, security review outcome and a way to report bugs. Publish only the features verified on the packaged build.

Record each milestone in the [development log](../DEVELOPMENT_LOG.md) with the commit, hardware, macOS, Qt kit, Xcode, packaging state, checks run and outstanding failures. Keep the [feature matrix](feature-matrix.md) explicit about which platform each result covers.
