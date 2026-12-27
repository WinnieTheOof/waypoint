import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: pane
    property bool privateWindow: false
    property var shell: null
    property var themePalette: null
    property var settingsModel: typeof browserSettings !== "undefined" ? browserSettings : null
    property var importModel: typeof browserImport !== "undefined" ? browserImport : null
    property string initialSection: ""

    property var searchResults: []
    property var shortcutRows: []
    property var detectedSources: []
    property var previewData: null
    property string importNotice: ""
    property string importError: ""
    property string tabListNotice: ""
    property string tabListError: ""
    property var defaultBrowserState: ({ supported: false, isDefault: false, current: "", error: "" })
    property string defaultBrowserMessage: ""

    readonly property color surfaceColor: themePalette?.surface ?? shell?.surface
        ?? (typeof theme !== "undefined" ? (theme.colors.lighter_background || Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.045))) : "#222222")
    readonly property color edgeColor: themePalette?.edge ?? shell?.edge
        ?? (typeof theme !== "undefined" ? Qt.alpha(theme.foreground, 0.16) : "#444444")
    readonly property color accentColor: themePalette?.accent
        ?? (typeof theme !== "undefined" ? theme.accent : "#4c8bf5")
    readonly property int cardRadius: Math.max(6, Math.min(12, (typeof theme !== "undefined" ? theme.radius : 0) || 8))

    readonly property var startupOptions: [
        { id: "restore", label: qsTr("Restore previous session") },
        { id: "blank", label: qsTr("Open a blank page") },
        { id: "homepage", label: qsTr("Open homepage") }
    ]

    readonly property var idleSuspendOptions: [
        { value: 0, label: qsTr("Never suspend background tabs") },
        { value: 15, label: qsTr("After 15 minutes") },
        { value: 30, label: qsTr("After 30 minutes") },
        { value: 60, label: qsTr("After 60 minutes") }
    ]

    readonly property var profileColors: [
        { hex: "", label: qsTr("Default") },
        { hex: "#2563eb", label: qsTr("Ocean") },
        { hex: "#059669", label: qsTr("Emerald") },
        { hex: "#7c3aed", label: qsTr("Violet") },
        { hex: "#d97706", label: qsTr("Amber") },
        { hex: "#e11d48", label: qsTr("Rose") }
    ]

    readonly property var quickLinks: [
        { title: qsTr("Downloads"), description: qsTr("Folder and save prompt"), route: "waypoint://settings/downloads", profileOnly: false },
        { title: qsTr("Privacy"), description: qsTr("Content blocking and site data"), route: "waypoint://settings/privacy", profileOnly: false },
        { title: qsTr("Site permissions"), description: qsTr("Camera, mic, and notifications"), route: "waypoint://settings/site-permissions", profileOnly: true },
        { title: qsTr("Browser permissions"), description: qsTr("Automatic companion actions"), route: "waypoint://settings/ai-permissions", profileOnly: false },
        { title: qsTr("Switch AI provider"), description: qsTr("Choose your AI provider"), route: "waypoint://settings/providers", profileOnly: false },
        { title: qsTr("Models & effort"), description: qsTr("Default model settings"), route: "waypoint://settings/models", profileOnly: false },
        { title: qsTr("Memory"), description: qsTr("Saved profile and companion facts"), route: "waypoint://settings/memory", profileOnly: true },
        { title: qsTr("Skills"), description: qsTr("Reusable companion workflows"), route: "waypoint://skills", profileOnly: true },
        { title: qsTr("Token usage"), description: qsTr("Token counts and model calls"), route: "waypoint://settings/usage", profileOnly: true }
    ]

    signal importRequested(var bookmarks, var history)
    signal navigateRequested(string route)
    signal statusChanged(string message)

    contentWidth: availableWidth
    clip: true

    function refreshSettings() {
        if (!settingsModel)
            return
        // Replacing the repeater while reporting an error discards the edited key.
        if (!shortcutRows.length || !settingsModel.shortcutError)
            shortcutRows = settingsModel.shortcutEntries()
        const engineIndex = searchEngineCombo.indexOfValue(settingsModel.searchEngine)
        if (engineIndex >= 0 && searchEngineCombo.currentIndex !== engineIndex)
            searchEngineCombo.currentIndex = engineIndex
        if (!customSearchUrlField.activeFocus && !settingsModel.customSearchUrlError)
            customSearchUrlField.text = settingsModel.customSearchUrl || ""
        const startupIndex = startupBehaviorCombo.indexOfValue(settingsModel.startupBehavior)
        if (startupIndex >= 0 && startupBehaviorCombo.currentIndex !== startupIndex)
            startupBehaviorCombo.currentIndex = startupIndex
        if (!homepageField.activeFocus && !settingsModel.homepageError)
            homepageField.text = settingsModel.homepage || ""
        const suspendIdx = idleSuspendCombo.indexOfValue(settingsModel.idleTabSuspendMinutes)
        if (suspendIdx >= 0 && idleSuspendCombo.currentIndex !== suspendIdx)
            idleSuspendCombo.currentIndex = suspendIdx
        updateSearchResults()
    }

    function saveHomepageUrl() {
        if (!settingsModel)
            return
        settingsModel.homepage = homepageField.text
        if (!settingsModel.homepageError)
            homepageField.text = settingsModel.homepage
    }

    function saveCustomSearchUrl() {
        if (!settingsModel)
            return
        settingsModel.customSearchUrl = customSearchUrlField.text
        if (!settingsModel.customSearchUrlError)
            customSearchUrlField.text = settingsModel.customSearchUrl
    }

    function updateSearchResults() {
        if (!settingsModel) {
            searchResults = []
            return
        }
        const query = settingsSearchField.text.trim()
        searchResults = query.length > 0 ? settingsModel.searchSettings(query) : []
    }

    function refreshSources() {
        if (!importModel) {
            detectedSources = []
            return
        }
        detectedSources = importModel.detectSources()
        if (detectedSources.length > 0 && !importPathField.text.trim())
            importPathField.text = detectedSources[0].path
    }

    function runPreview() {
        importNotice = ""
        importError = ""
        previewData = null
        if (!importModel)
            return
        const result = importModel.previewImport(importPathField.text)
        previewData = result
        if (!result.ok) {
            importError = result.error || qsTr("Could not preview the selected import source.")
            return
        }
        importNotice = qsTr("Found %1 bookmarks and %2 history items.")
            .arg(result.bookmarkCount || 0)
            .arg(result.historyCount || 0)
    }

    function runImport() {
        importNotice = ""
        importError = ""
        if (!importModel || privateWindow)
            return
        const result = importModel.parseImport(importPathField.text)
        if (!result.ok) {
            importError = result.error || qsTr("Could not import browser data from the selected source.")
            return
        }
        const bookmarks = result.bookmarks || []
        const history = result.history || []
        previewData = {
            ok: true,
            sourceType: result.sourceType || "",
            bookmarkCount: bookmarks.length,
            historyCount: history.length,
            warnings: result.warnings || [],
            error: ""
        }
        importRequested(bookmarks, history)
        const summary = qsTr("Imported %1 bookmarks and %2 history items.")
            .arg(bookmarks.length)
            .arg(history.length)
        importNotice = summary
        statusChanged(summary)
    }

    function runTabListPreview() {
        tabListNotice = ""
        tabListError = ""
        if (!importModel)
            return
        const result = importModel.previewTabList(tabListPathField.text)
        if (!result.ok) {
            tabListError = result.error || qsTr("Could not preview the selected tab list.")
            return
        }
        tabListNotice = qsTr("Found %1 tabs (%2 skipped).")
            .arg(result.tabCount || 0)
            .arg(result.skippedCount || 0)
    }

    function runTabListImport(mode) {
        tabListNotice = ""
        tabListError = ""
        if (!importModel)
            return
        if (mode === "bookmark" && privateWindow)
            return
        const result = importModel.importTabList(tabListPathField.text)
        if (!result.ok) {
            tabListError = result.error || qsTr("Could not import the selected tab list.")
            return
        }
        const tabs = result.tabs || []
        if (mode === "bookmark") {
            const bookmarks = tabs.map(function(entry) {
                return { url: entry.url, title: entry.title, folder: "" }
            })
            importRequested(bookmarks, [])
            const summary = qsTr("Bookmarked %1 tabs.").arg(bookmarks.length)
            tabListNotice = summary
            statusChanged(summary)
            return
        }
        let opened = 0
        for (let i = 0; i < tabs.length; ++i) {
            const url = tabs[i].url
            if (!url)
                continue
            if (shell && typeof shell.openTab === "function") {
                shell.openTab(url, i === 0)
                opened += 1
            }
        }
        const summary = qsTr("Opened %1 tabs.").arg(opened)
        tabListNotice = summary
        statusChanged(summary)
    }

    function openSection(sectionId) {
        let target = null
        if (sectionId === "import" || sectionId === "browser-import")
            target = importSection
        else if (sectionId === "shortcuts")
            target = shortcutsSection
        else if (sectionId === "search-engine" || sectionId === "startup" || sectionId === "tab-lifecycle" || sectionId === "default-browser")
            target = generalSection
        if (target && pane.contentItem)
            pane.contentItem.contentY = Math.max(0, target.y - 8)
    }

    Component.onCompleted: {
        refreshSettings()
        refreshSources()
        if (initialSection)
            Qt.callLater(function() { pane.openSection(pane.initialSection) })
    }

    onVisibleChanged: {
        if (visible) {
            refreshSettings()
            if (!privateWindow && settingsModel && typeof settingsModel.defaultBrowserStatus === "function")
                defaultBrowserState = settingsModel.defaultBrowserStatus()
            if (initialSection)
                Qt.callLater(function() { pane.openSection(pane.initialSection) })
        }
    }

    onInitialSectionChanged: {
        if (visible && initialSection)
            Qt.callLater(function() { pane.openSection(pane.initialSection) })
    }

    Connections {
        target: pane.settingsModel
        function onChanged() { pane.refreshSettings() }
    }

    ColumnLayout {
        width: pane.availableWidth
        spacing: 14

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6

            Label {
                Layout.fillWidth: true
                text: qsTr("Browser settings")
                font.pixelSize: 22
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }

            Label {
                Layout.fillWidth: true
                visible: pane.privateWindow
                text: qsTr("Changes in a private window apply only to this session.")
                wrapMode: Text.Wrap
            }

            TextField {
                id: settingsSearchField
                objectName: "settingsSearchField"
                Layout.fillWidth: true
                placeholderText: qsTr("Search settings…")
                onTextChanged: pane.updateSearchResults()
            }

            Frame {
                Layout.fillWidth: true
                visible: settingsSearchField.text.trim().length > 0
                background: Rectangle {
                    color: pane.surfaceColor
                    border.color: pane.edgeColor
                    border.width: 1
                    radius: pane.cardRadius
                }

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 4

                    Label {
                        Layout.fillWidth: true
                        visible: pane.searchResults.length === 0
                        text: qsTr("No matching settings.")
                    }

                    Repeater {
                        model: pane.searchResults
                        delegate: ItemDelegate {
                            required property var modelData
                            objectName: "settingsSearchResult-" + modelData.id
                            Layout.fillWidth: true
                            contentItem: ColumnLayout {
                                spacing: 2
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label {
                                        Layout.fillWidth: true
                                        text: modelData.title
                                        textFormat: Text.PlainText
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }
                                    Label {
                                        text: modelData.section
                                        textFormat: Text.PlainText
                                        opacity: 0.7
                                    }
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.description
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    opacity: 0.85
                                }
                            }
                            onClicked: {
                                if (modelData.route === "waypoint://settings")
                                    pane.openSection(modelData.id)
                                else if (modelData.route === "waypoint://settings/import")
                                    pane.openSection("import")
                                else
                                    pane.navigateRequested(modelData.route)
                            }
                        }
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6

            Label {
                Layout.fillWidth: true
                text: qsTr("Quick navigation")
                font.pixelSize: 16
                font.weight: Font.DemiBold
            }

            GridLayout {
                Layout.fillWidth: true
                columns: width >= 640 ? 4 : (width >= 360 ? 2 : 1)
                rowSpacing: 8
                columnSpacing: 8

                Repeater {
                    model: pane.quickLinks
                    delegate: Frame {
                        required property var modelData
                        readonly property bool unavailable: pane.privateWindow && modelData.profileOnly
                        Layout.fillWidth: true
                        opacity: unavailable ? 0.5 : 1.0
                        background: Rectangle {
                            color: pane.surfaceColor
                            border.color: pane.edgeColor
                            border.width: 1
                            radius: pane.cardRadius
                        }

                        ColumnLayout {
                            anchors.fill: parent
                            spacing: 4

                            Label {
                                Layout.fillWidth: true
                                text: modelData.title
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                text: modelData.description
                                wrapMode: Text.Wrap
                                opacity: 0.8
                            }
                            Button {
                                objectName: "quickNav-" + modelData.route
                                text: qsTr("Open")
                                enabled: !unavailable
                                onClicked: pane.navigateRequested(modelData.route)
                            }
                        }
                    }
                }
            }
        }

        Frame {
            id: generalSection
            Layout.fillWidth: true
            background: Rectangle {
                color: pane.surfaceColor
                border.color: pane.edgeColor
                border.width: 1
                radius: pane.cardRadius
            }

            ColumnLayout {
                anchors.fill: parent
                spacing: 10

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Search engine & startup")
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Default search engine")
                }

                ComboBox {
                    id: searchEngineCombo
                    objectName: "searchEngineCombo"
                    Layout.fillWidth: true
                    model: pane.settingsModel ? pane.settingsModel.searchEngines : []
                    textRole: "label"
                    valueRole: "id"
                    onActivated: {
                        if (pane.settingsModel && currentValue)
                            pane.settingsModel.searchEngine = currentValue
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: searchEngineCombo.currentValue === "custom"
                        || Boolean(pane.settingsModel && pane.settingsModel.customSearchUrl)
                    spacing: 4

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Custom search URL template")
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        TextField {
                            id: customSearchUrlField
                            objectName: "customSearchUrlField"
                            Layout.fillWidth: true
                            placeholderText: "https://example.com/search?q=%s"
                            onAccepted: pane.saveCustomSearchUrl()
                        }
                        Button {
                            objectName: "saveCustomSearchUrl"
                            text: qsTr("Save")
                            onClicked: pane.saveCustomSearchUrl()
                        }
                    }

                    Label {
                        objectName: "customSearchUrlErrorLabel"
                        Layout.fillWidth: true
                        visible: Boolean(pane.settingsModel && pane.settingsModel.customSearchUrlError)
                        text: pane.settingsModel ? pane.settingsModel.customSearchUrlError : ""
                        textFormat: Text.PlainText
                        color: pane.accentColor
                        wrapMode: Text.Wrap
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("On startup")
                }

                ComboBox {
                    id: startupBehaviorCombo
                    objectName: "startupBehaviorCombo"
                    Layout.fillWidth: true
                    model: pane.startupOptions
                    textRole: "label"
                    valueRole: "id"
                    onActivated: {
                        if (pane.settingsModel && currentValue)
                            pane.settingsModel.startupBehavior = currentValue
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Homepage")
                }

                RowLayout {
                    Layout.fillWidth: true
                    TextField {
                        id: homepageField
                        objectName: "homepageField"
                        Layout.fillWidth: true
                        placeholderText: "https://example.com"
                        onAccepted: pane.saveHomepageUrl()
                    }
                    Button {
                        objectName: "saveHomepage"
                        text: qsTr("Save")
                        onClicked: pane.saveHomepageUrl()
                    }
                }

                Label {
                    objectName: "homepageErrorLabel"
                    Layout.fillWidth: true
                    visible: Boolean(pane.settingsModel && pane.settingsModel.homepageError)
                    text: pane.settingsModel ? pane.settingsModel.homepageError : ""
                    textFormat: Text.PlainText
                    color: pane.accentColor
                    wrapMode: Text.Wrap
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Pause idle background tabs")
                }

                ComboBox {
                    id: idleSuspendCombo
                    objectName: "idleSuspendCombo"
                    Layout.fillWidth: true
                    model: pane.idleSuspendOptions
                    textRole: "label"
                    valueRole: "value"
                    onActivated: {
                        if (pane.settingsModel && typeof currentValue === "number")
                            pane.settingsModel.idleTabSuspendMinutes = currentValue
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Profile accent color")
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 6
                    Repeater {
                        model: pane.profileColors
                        delegate: Button {
                            required property var modelData
                            readonly property bool selected: pane.settingsModel
                                && pane.settingsModel.profileAccentColor === modelData.hex
                            highlighted: selected
                            text: modelData.label
                            onClicked: if (pane.settingsModel) pane.settingsModel.profileAccentColor = modelData.hex
                        }
                    }
                }

                ColumnLayout {
                    objectName: "defaultBrowserSection"
                    Layout.fillWidth: true
                    visible: !pane.privateWindow
                    spacing: 4

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Default browser")
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Label {
                            objectName: "defaultBrowserStatusLabel"
                            Layout.fillWidth: true
                            text: Qt.platform.os === "osx"
                                ? (pane.defaultBrowserState.error
                                    || qsTr("To set Waypoint as your default browser on macOS, open System Settings → Desktop & Dock → Default web browser."))
                                : pane.defaultBrowserState.isDefault
                                    ? qsTr("Waypoint is your default web browser.")
                                    : pane.defaultBrowserState.supported
                                        ? (pane.defaultBrowserState.current
                                            ? qsTr("Current default: %1").arg(pane.defaultBrowserState.current)
                                            : qsTr("Waypoint is not currently set as the default browser."))
                                        : (pane.defaultBrowserState.error || qsTr("Default browser registration is unavailable on this desktop."))
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            opacity: 0.82
                        }
                        Button {
                            objectName: "setDefaultBrowserButton"
                            visible: Qt.platform.os !== "osx"
                            text: pane.defaultBrowserState.isDefault ? qsTr("Default") : qsTr("Set as default")
                            enabled: pane.defaultBrowserState.supported && !pane.defaultBrowserState.isDefault
                            onClicked: {
                                if (!pane.settingsModel)
                                    return
                                const res = pane.settingsModel.setAsDefaultBrowser()
                                pane.defaultBrowserMessage = res.message || ""
                                pane.defaultBrowserState = pane.settingsModel.defaultBrowserStatus()
                                if (pane.defaultBrowserMessage)
                                    pane.statusChanged(pane.defaultBrowserMessage)
                            }
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: Boolean(pane.defaultBrowserMessage)
                        text: pane.defaultBrowserMessage
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        opacity: 0.78
                    }
                }
            }
        }

        Frame {
            id: shortcutsSection
            Layout.fillWidth: true
            background: Rectangle {
                color: pane.surfaceColor
                border.color: pane.edgeColor
                border.width: 1
                radius: pane.cardRadius
            }

            ColumnLayout {
                anchors.fill: parent
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Keyboard shortcuts")
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                    }
                    Button {
                        objectName: "resetShortcutsButton"
                        text: qsTr("Reset shortcuts")
                        onClicked: {
                            if (pane.settingsModel)
                                pane.settingsModel.resetShortcuts()
                        }
                    }
                }

                Label {
                    objectName: "shortcutErrorLabel"
                    Layout.fillWidth: true
                    visible: Boolean(pane.settingsModel && pane.settingsModel.shortcutError)
                    text: pane.settingsModel ? pane.settingsModel.shortcutError : ""
                    textFormat: Text.PlainText
                    color: pane.accentColor
                    wrapMode: Text.Wrap
                }

                Repeater {
                    model: pane.shortcutRows
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 8

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Label {
                                Layout.fillWidth: true
                                text: modelData.label
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: modelData.sequence !== modelData.defaultSequence
                                text: qsTr("Default: %1").arg(modelData.defaultSequence)
                                textFormat: Text.PlainText
                                opacity: 0.7
                                elide: Text.ElideRight
                            }
                        }

                        TextField {
                            id: sequenceField
                            objectName: "shortcutField-" + modelData.id
                            Layout.preferredWidth: 160
                            text: modelData.sequence
                            placeholderText: modelData.defaultSequence
                            onAccepted: {
                                if (pane.settingsModel)
                                    pane.settingsModel.setShortcut(modelData.id, text)
                            }
                        }

                        Button {
                            objectName: "applyShortcut-" + modelData.id
                            text: qsTr("Apply")
                            onClicked: {
                                if (pane.settingsModel)
                                    pane.settingsModel.setShortcut(modelData.id, sequenceField.text)
                            }
                        }
                    }
                }
            }
        }

        Frame {
            id: importSection
            Layout.fillWidth: true
            background: Rectangle {
                color: pane.surfaceColor
                border.color: pane.edgeColor
                border.width: 1
                radius: pane.cardRadius
            }

            ColumnLayout {
                anchors.fill: parent
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Import browser data")
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                    }
                    Button {
                        objectName: "detectImportSourcesButton"
                        text: qsTr("Detect browsers")
                        onClicked: pane.refreshSources()
                    }
                }

                Label {
                    Layout.fillWidth: true
                    visible: pane.privateWindow
                    text: qsTr("Importing bookmarks and history is available in regular browser profiles.")
                    wrapMode: Text.Wrap
                }

                Label {
                    Layout.fillWidth: true
                    visible: pane.detectedSources.length === 0
                    text: qsTr("No local browser profiles detected.")
                    opacity: 0.8
                }

                ComboBox {
                    id: importSourceCombo
                    objectName: "importSourceCombo"
                    Layout.fillWidth: true
                    visible: pane.detectedSources.length > 0
                    model: pane.detectedSources
                    textRole: "label"
                    valueRole: "path"
                    onActivated: {
                        if (currentValue)
                            importPathField.text = currentValue
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Profile folder or bookmark/history file path")
                }

                TextField {
                    id: importPathField
                    objectName: "importPathField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Path to profile folder, Bookmarks, bookmarks.html, or History")
                }

                RowLayout {
                    Layout.fillWidth: true
                    Button {
                        objectName: "previewImportButton"
                        text: qsTr("Preview")
                        enabled: importPathField.text.trim().length > 0
                        onClicked: pane.runPreview()
                    }
                    Button {
                        objectName: "runImportButton"
                        text: qsTr("Import")
                        enabled: !pane.privateWindow && importPathField.text.trim().length > 0
                        onClicked: pane.runImport()
                    }
                }

                Label {
                    objectName: "importNoticeLabel"
                    Layout.fillWidth: true
                    visible: pane.importNotice.length > 0
                    text: pane.importNotice
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }

                Label {
                    objectName: "importErrorLabel"
                    Layout.fillWidth: true
                    visible: pane.importError.length > 0
                    text: pane.importError
                    textFormat: Text.PlainText
                    color: pane.accentColor
                    wrapMode: Text.Wrap
                }

                Repeater {
                    model: pane.previewData?.warnings || []
                    delegate: Label {
                        required property var modelData
                        Layout.fillWidth: true
                        text: modelData
                        textFormat: Text.PlainText
                        opacity: 0.8
                        wrapMode: Text.Wrap
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: pane.edgeColor
                    opacity: 0.6
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Import tab list or reading list")
                    font.weight: Font.DemiBold
                }

                TextField {
                    id: tabListPathField
                    objectName: "tabListPathField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Path to OneTab .txt, Firefox session .json, generic .json, or Safari/Netscape .html")
                }

                RowLayout {
                    Layout.fillWidth: true
                    Button {
                        objectName: "previewTabListButton"
                        text: qsTr("Preview")
                        enabled: tabListPathField.text.trim().length > 0
                        onClicked: pane.runTabListPreview()
                    }
                    Button {
                        objectName: "bookmarkTabListButton"
                        text: qsTr("Bookmark tabs")
                        enabled: !pane.privateWindow && tabListPathField.text.trim().length > 0
                        onClicked: pane.runTabListImport("bookmark")
                    }
                    Button {
                        objectName: "openTabListButton"
                        text: qsTr("Open tabs")
                        enabled: tabListPathField.text.trim().length > 0
                        onClicked: pane.runTabListImport("open")
                    }
                }

                Label {
                    objectName: "tabListNoticeLabel"
                    Layout.fillWidth: true
                    visible: pane.tabListNotice.length > 0
                    text: pane.tabListNotice
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }

                Label {
                    objectName: "tabListErrorLabel"
                    Layout.fillWidth: true
                    visible: pane.tabListError.length > 0
                    text: pane.tabListError
                    textFormat: Text.PlainText
                    color: pane.accentColor
                    wrapMode: Text.Wrap
                }
            }
        }
    }
}
