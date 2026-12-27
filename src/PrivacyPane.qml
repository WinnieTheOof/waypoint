import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: pane
    property bool privateWindow: false
    property var blocker: typeof contentBlocker !== "undefined" ? contentBlocker : null
    property var dataManager: typeof siteDataManager !== "undefined" ? siteDataManager : null
    property string profileDir: ""
    property var summary: ({})
    property string notice: ""
    readonly property color dividerColor: typeof theme !== "undefined"
        ? Qt.alpha(theme.foreground, 0.16) : Qt.rgba(0.5, 0.5, 0.5, 0.25)
    readonly property color mutedColor: typeof theme !== "undefined"
        ? Qt.alpha(theme.foreground, 0.7) : Qt.rgba(0.5, 0.5, 0.5, 0.75)

    signal statusChanged(string message)
    signal clearRequested(var options)
    signal localResetCompleted(var result)
    signal supportLogExported(string path)

    onVisibleChanged: {
        if (visible)
            refreshSummary()
    }
    Component.onCompleted: refreshSummary()

    function setNotice(message) {
        notice = message
        statusChanged(message)
    }

    function refreshSummary() {
        summary = dataManager ? dataManager.storageSummary(profileDir) : {}
    }

    function formattedCategory(key) {
        const entry = summary ? summary[key] : null
        if (!entry)
            return "0 B"
        return qsTr("%1 (%2 files)").arg(entry.formatted || "0 B").arg(entry.files || 0)
    }

    function selectedResetScopes() {
        return {
            chats: resetChats.checked,
            meetings: resetMeetings.checked,
            reports: resetReports.checked,
            settings: resetSettings.checked,
            privacy: resetPrivacy.checked,
            models: resetModels.checked,
            companions: resetCompanions.checked,
            cache: resetCache.checked
        }
    }

    function hasResetScopeSelected() {
        return resetChats.checked || resetMeetings.checked || resetReports.checked
            || resetSettings.checked || resetPrivacy.checked || resetModels.checked
            || resetCompanions.checked || resetCache.checked
    }

    function addAllowlistFromField() {
        if (!blocker || allowlistHostField.text.trim().length === 0)
            return
        blocker.setHostAllowlisted(allowlistHostField.text, true)
        allowlistHostField.clear()
    }

    function addCustomRuleFromField() {
        if (!blocker || customRuleField.text.trim().length === 0)
            return
        if (blocker.addCustomRule(customRuleField.text)) {
            customRuleField.clear()
        } else {
            setNotice(qsTr("Rule was invalid or already exists."))
        }
    }

    Connections {
        target: pane.dataManager
        function onDataChanged() { pane.refreshSummary() }
    }

    Dialog {
        id: resetConfirmDialog
        objectName: "localResetConfirmDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Reset local profile data")
        ColumnLayout {
            width: 340
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: qsTr("This permanently deletes the selected local files from this profile. This action cannot be undone.")
                wrapMode: Text.Wrap
            }
        }
        footer: RowLayout {
            Item { Layout.fillWidth: true }
            Button {
                text: qsTr("Cancel")
                onClicked: resetConfirmDialog.close()
            }
            Button {
                objectName: "confirmLocalResetButton"
                text: qsTr("Reset local data")
                onClicked: {
                    resetConfirmDialog.close()
                    if (!pane.dataManager)
                        return
                    const result = pane.dataManager.resetLocalProfileData(pane.profileDir, pane.selectedResetScopes())
                    pane.refreshSummary()
                    pane.localResetCompleted(result)
                    if (result.ok) {
                        const removed = result.removedFiles || 0
                        const resetCount = result.resetScopes ? result.resetScopes.length : 0
                        if (removed > 0)
                            pane.setNotice(qsTr("Removed %1 local files.").arg(removed))
                        else if (resetCount > 0)
                            pane.setNotice(qsTr("Selected local profile data reset."))
                        else
                            pane.setNotice(qsTr("Removed %1 local files.").arg(0))
                    } else {
                        pane.setNotice(result.error || qsTr("Could not reset local profile data."))
                    }
                }
            }
        }
    }

    ScrollView {
        id: scrollView
        anchors.fill: parent
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            width: scrollView.availableWidth
            spacing: 14

        Label {
            Layout.fillWidth: true
            text: qsTr("Privacy and content blocking")
            font.pixelSize: 22
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }

        Label {
            Layout.fillWidth: true
            visible: pane.notice !== ""
            text: pane.notice
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: typeof theme !== "undefined" ? theme.accent : palette.highlight
        }

        // Section 1: Content Blocker toggles & stats
        Label {
            text: qsTr("Ad and tracker blocking")
            font.pixelSize: 16
            font.weight: Font.DemiBold
        }

        Switch {
            id: blockerEnabledSwitch
            objectName: "blockerEnabledSwitch"
            text: qsTr("Block ads and trackers")
            checked: Boolean(pane.blocker?.enabled)
            enabled: Boolean(pane.blocker)
            onToggled: if (pane.blocker) pane.blocker.enabled = checked
        }

        Switch {
            id: cosmeticEnabledSwitch
            objectName: "cosmeticEnabledSwitch"
            text: qsTr("Hide page ad elements")
            checked: Boolean(pane.blocker?.cosmeticEnabled)
            enabled: Boolean(pane.blocker && pane.blocker.enabled)
            onToggled: if (pane.blocker) pane.blocker.cosmeticEnabled = checked
        }

        RowLayout {
            Layout.fillWidth: true
            Label {
                objectName: "blockedCountLabel"
                Layout.fillWidth: true
                text: qsTr("Blocked requests: %1").arg(pane.blocker ? pane.blocker.blockedCount : 0)
            }
            Button {
                objectName: "resetBlockedCount"
                text: qsTr("Reset counter")
                enabled: Boolean(pane.blocker && pane.blocker.blockedCount > 0)
                onClicked: if (pane.blocker) pane.blocker.resetBlockedCount()
            }
        }

        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: pane.dividerColor }

        // Section 2: Filter lists & EasyList import
        Label {
            text: qsTr("Filter lists")
            font.pixelSize: 16
            font.weight: Font.DemiBold
        }

        Repeater {
            model: pane.blocker ? pane.blocker.filterLists : []
            delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                CheckBox {
                    Layout.fillWidth: true
                    text: modelData.name + (modelData.url ? "\n" + modelData.url : "")
                        + (modelData.lastError ? "\n" + modelData.lastError : "")
                    checked: Boolean(modelData.enabled)
                    onToggled: if (pane.blocker) pane.blocker.setFilterListEnabled(modelData.id, checked)
                }
                Label {
                    text: qsTr("%1 rules").arg(modelData.ruleCount || 0)
                    color: pane.mutedColor
                }
                Button {
                    visible: Boolean(modelData.url) && !pane.privateWindow
                    enabled: Boolean(modelData.enabled) && !modelData.updating
                    text: modelData.updating ? qsTr("Updating…") : qsTr("Refresh")
                    onClicked: pane.blocker.refreshSubscription(modelData.id)
                }
                ToolButton {
                    visible: !modelData.builtIn
                    text: "×"
                    Accessible.name: qsTr("Remove filter list")
                    onClicked: if (pane.blocker) pane.blocker.removeFilterList(modelData.id)
                }
            }
        }

        ColumnLayout {
            visible: !pane.privateWindow
            Layout.fillWidth: true
            Label {
                text: qsTr("Subscribe to a trusted EasyList URL. Updates are manual.")
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            TextField {
                id: subscriptionName
                placeholderText: qsTr("Filter list name")
                Layout.fillWidth: true
            }
            RowLayout {
                Layout.fillWidth: true
                TextField {
                    id: subscriptionUrl
                    placeholderText: "https://example.org/easylist.txt"
                    Layout.fillWidth: true
                }
                Button {
                    text: qsTr("Subscribe and download")
                    enabled: Boolean(pane.blocker) && subscriptionName.text.trim().length > 0
                        && subscriptionUrl.text.trim().length > 0
                    onClicked: {
                        if (pane.blocker.addSubscription(subscriptionName.text, subscriptionUrl.text.trim())) {
                            subscriptionName.clear()
                            subscriptionUrl.clear()
                        } else {
                            pane.setNotice(qsTr("Enter a new HTTPS filter list URL."))
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            text: qsTr("Import EasyList filter rules")
            font.weight: Font.Medium
        }

        TextField {
            id: filterListNameField
            objectName: "filterListNameField"
            Layout.fillWidth: true
            placeholderText: qsTr("Filter list name")
            selectByMouse: true
        }

        Frame {
            Layout.fillWidth: true
            Layout.preferredHeight: 96
            padding: 4
            ScrollView {
                anchors.fill: parent
                contentWidth: availableWidth
                clip: true
                TextArea {
                    id: filterListTextArea
                    objectName: "filterListTextArea"
                    placeholderText: qsTr("Paste EasyList rules (for example ||ads.example.com^ or ##.ad-banner)")
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.Wrap
                    selectByMouse: true
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Button {
                objectName: "importFilterListButton"
                text: qsTr("Import filter list")
                enabled: Boolean(pane.blocker)
                    && filterListNameField.text.trim().length > 0
                    && filterListTextArea.text.trim().length > 0
                onClicked: {
                    if (!pane.blocker)
                        return
                    if (pane.blocker.importFilterList(filterListNameField.text, filterListTextArea.text)) {
                        filterListNameField.clear()
                        filterListTextArea.clear()
                        pane.setNotice(qsTr("Filter list imported."))
                    } else {
                        pane.setNotice(qsTr("Could not import filter list. Check the rule format."))
                    }
                }
            }
            Item { Layout.fillWidth: true }
        }

        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: pane.dividerColor }

        // Section 3: Allowlisted sites
        Label {
            text: qsTr("Allowlisted sites")
            font.pixelSize: 16
            font.weight: Font.DemiBold
        }

        RowLayout {
            Layout.fillWidth: true
            TextField {
                id: allowlistHostField
                objectName: "allowlistHostField"
                Layout.fillWidth: true
                placeholderText: qsTr("Enter a host to allow (for example example.com)")
                selectByMouse: true
                onAccepted: pane.addAllowlistFromField()
            }
            Button {
                id: addAllowlistButton
                objectName: "addAllowlistHost"
                text: qsTr("Allow site")
                enabled: Boolean(pane.blocker) && allowlistHostField.text.trim().length > 0
                onClicked: pane.addAllowlistFromField()
            }
        }

        Label {
            visible: !pane.blocker || pane.blocker.allowlistedHosts.length === 0
            text: qsTr("No allowlisted sites.")
            color: pane.mutedColor
        }

        Repeater {
            model: pane.blocker ? pane.blocker.allowlistedHosts : []
            delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: modelData
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                }
                ToolButton {
                    text: "×"
                    Accessible.name: qsTr("Remove allowlisted site")
                    onClicked: if (pane.blocker) pane.blocker.setHostAllowlisted(modelData, false)
                }
            }
        }

        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: pane.dividerColor }

        // Section 4: Custom rules
        Label {
            text: qsTr("Custom rules")
            font.pixelSize: 16
            font.weight: Font.DemiBold
        }

        RowLayout {
            Layout.fillWidth: true
            TextField {
                id: customRuleField
                objectName: "customRuleField"
                Layout.fillWidth: true
                placeholderText: qsTr("Add a network or cosmetic rule (for example ||tracker.example^)")
                selectByMouse: true
                onAccepted: pane.addCustomRuleFromField()
            }
            Button {
                id: addCustomRuleButton
                objectName: "addCustomRule"
                text: qsTr("Add rule")
                enabled: Boolean(pane.blocker) && customRuleField.text.trim().length > 0
                onClicked: pane.addCustomRuleFromField()
            }
        }

        Label {
            visible: !pane.blocker || pane.blocker.customRules.length === 0
            text: qsTr("No custom rules.")
            color: pane.mutedColor
        }

        Repeater {
            model: pane.blocker ? pane.blocker.customRules : []
            delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: modelData
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                }
                ToolButton {
                    text: "×"
                    Accessible.name: qsTr("Remove custom rule")
                    onClicked: if (pane.blocker) pane.blocker.removeCustomRule(modelData)
                }
            }
        }

        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: pane.dividerColor }

        // Section 5: Storage usage breakdown
        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: qsTr("Storage usage")
                font.pixelSize: 16
                font.weight: Font.DemiBold
            }
            Button {
                objectName: "refreshStorageSummary"
                text: qsTr("Refresh")
                enabled: Boolean(pane.dataManager)
                onClicked: pane.refreshSummary()
            }
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 16
            rowSpacing: 4

            Label { text: qsTr("Chats") }
            Label { text: pane.formattedCategory("chats"); Layout.alignment: Qt.AlignRight }

            Label { text: qsTr("Meetings") }
            Label { text: pane.formattedCategory("meetings"); Layout.alignment: Qt.AlignRight }

            Label { text: qsTr("Workspace") }
            Label { text: pane.formattedCategory("workspace"); Layout.alignment: Qt.AlignRight }

            Label { text: qsTr("Settings") }
            Label { text: pane.formattedCategory("settings"); Layout.alignment: Qt.AlignRight }

            Label { text: qsTr("Site storage") }
            Label { text: pane.formattedCategory("siteStorage"); Layout.alignment: Qt.AlignRight }

            Label { text: qsTr("Web data") }
            Label { text: pane.formattedCategory("webData"); Layout.alignment: Qt.AlignRight }

            Label { text: qsTr("Total"); font.weight: Font.DemiBold }
            Label {
                objectName: "storageTotalLabel"
                text: pane.formattedCategory("total")
                font.weight: Font.DemiBold
                Layout.alignment: Qt.AlignRight
            }
        }

        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: pane.dividerColor }

        // Section 6: Clear browsing data
        Label {
            text: qsTr("Clear browsing data")
            font.pixelSize: 16
            font.weight: Font.DemiBold
        }

        Label {
            Layout.fillWidth: true
            text: qsTr("Close site tabs first. Open pages can recreate cleared site storage.")
            color: pane.mutedColor
            wrapMode: Text.Wrap
        }

        CheckBox {
            id: clearHttpCache
            objectName: "clearHttpCacheCheck"
            text: qsTr("HTTP cache")
            checked: true
        }
        CheckBox {
            id: clearSiteStorage
            objectName: "clearSiteStorageCheck"
            enabled: !pane.privateWindow && Boolean(pane.dataManager)
            text: qsTr("Site storage (LocalStorage & IndexedDB)")
        }
        CheckBox {
            id: clearCookies
            objectName: "clearCookiesCheck"
            text: qsTr("Cookies")
            checked: true
        }
        CheckBox {
            id: clearHistory
            objectName: "clearHistoryCheck"
            text: qsTr("Browsing history")
            checked: true
        }
        CheckBox {
            id: clearSitePermissions
            objectName: "clearSitePermissionsCheck"
            text: qsTr("Saved site permissions")
            checked: false
            enabled: !pane.privateWindow
        }
        CheckBox {
            id: clearDownloadHistory
            objectName: "clearDownloadHistoryCheck"
            text: qsTr("Download history")
            checked: false
            enabled: !pane.privateWindow
        }

        RowLayout {
            Layout.fillWidth: true
            Button {
                objectName: "clearBrowsingDataButton"
                text: qsTr("Clear selected data")
                enabled: (clearSiteStorage.enabled && clearSiteStorage.checked) || clearHttpCache.checked || clearCookies.checked || clearHistory.checked
                    || (clearSitePermissions.enabled && clearSitePermissions.checked)
                    || (clearDownloadHistory.enabled && clearDownloadHistory.checked)
                onClicked: {
                    if (clearSiteStorage.enabled && clearSiteStorage.checked) {
                        const result = pane.dataManager.resetLocalProfileData(pane.profileDir, { siteStorage: true })
                        if (!result.ok) {
                            pane.setNotice(result.error)
                            return
                        }
                    }
                    pane.clearRequested({
                        httpCache: clearHttpCache.checked,
                        cookies: clearCookies.checked,
                        visitedLinks: clearHistory.checked,
                        history: clearHistory.checked,
                        sitePermissions: !pane.privateWindow && clearSitePermissions.checked,
                        downloadHistory: !pane.privateWindow && clearDownloadHistory.checked
                    })
                    pane.setNotice(qsTr("Selected browsing data cleared."))
                    pane.refreshSummary()
                }
            }
            Item { Layout.fillWidth: true }
        }

        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: pane.dividerColor }

        // Section 7: Local profile reset
        Label {
            text: qsTr("Local profile reset")
            font.pixelSize: 16
            font.weight: Font.DemiBold
        }

        Label {
            Layout.fillWidth: true
            visible: pane.privateWindow
            text: qsTr("Local profile reset is unavailable in a private window.")
            color: pane.mutedColor
            wrapMode: Text.Wrap
        }

        ColumnLayout {
            Layout.fillWidth: true
            enabled: !pane.privateWindow && Boolean(pane.dataManager)
            spacing: 2

            CheckBox { id: resetChats; objectName: "resetChatsCheck"; text: qsTr("Saved chats") }
            CheckBox { id: resetMeetings; objectName: "resetMeetingsCheck"; text: qsTr("Meeting recordings, notes and dashboard tasks") }
            CheckBox { id: resetReports; objectName: "resetReportsCheck"; text: qsTr("Saved report files") }
            CheckBox { id: resetSettings; objectName: "resetSettingsCheck"; text: qsTr("Browser settings") }
            CheckBox { id: resetPrivacy; objectName: "resetPrivacyCheck"; text: qsTr("Content blocker rules and allowlist") }
            CheckBox { id: resetModels; objectName: "resetModelsCheck"; text: qsTr("Model preferences") }
            CheckBox { id: resetCompanions; objectName: "resetCompanionsCheck"; text: qsTr("Companion attachments and avatars") }
            CheckBox { id: resetCache; objectName: "resetCacheCheck"; text: qsTr("Local cache files") }
        }

        RowLayout {
            Layout.fillWidth: true
            Button {
                objectName: "openLocalResetDialog"
                text: qsTr("Reset local data…")
                enabled: !pane.privateWindow && Boolean(pane.dataManager) && pane.hasResetScopeSelected()
                onClicked: resetConfirmDialog.open()
            }
            Item { Layout.fillWidth: true }
        }

        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: pane.dividerColor }

        // Section 8: Support diagnostics log export
        Label {
            text: qsTr("Support diagnostics")
            font.pixelSize: 16
            font.weight: Font.DemiBold
        }

        Label {
            Layout.fillWidth: true
            text: qsTr("Export a local support log with system info and storage counts. URL queries, user info, home paths, tokens, cookies, messages, and memories are automatically redacted.")
            color: pane.mutedColor
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.fillWidth: true
            Button {
                objectName: "exportSupportLogButton"
                text: qsTr("Export support log")
                enabled: Boolean(pane.dataManager)
                onClicked: {
                    if (!pane.dataManager)
                        return
                    const diagnostics = {
                        contentBlockerEnabled: Boolean(pane.blocker?.enabled),
                        cosmeticFilteringEnabled: Boolean(pane.blocker?.cosmeticEnabled),
                        blockedRequestCount: pane.blocker ? pane.blocker.blockedCount : 0,
                        filterListCount: pane.blocker ? pane.blocker.filterLists.length : 0,
                        allowlistedHostCount: pane.blocker ? pane.blocker.allowlistedHosts.length : 0,
                        customRuleCount: pane.blocker ? pane.blocker.customRules.length : 0
                    }
                    const result = pane.dataManager.exportSupportLog("", diagnostics)
                    if (result.ok) {
                        pane.supportLogExported(result.path)
                        pane.setNotice(qsTr("Support log exported to %1").arg(result.path))
                    } else {
                        pane.setNotice(result.error || qsTr("Could not export the support log."))
                    }
                }
            }
            Item { Layout.fillWidth: true }
        }

        Item { implicitHeight: 12 }
    }
    }
}
