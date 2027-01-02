pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Templates as T
import ".."

ColumnLayout {
    id: root
    required property var win

    property string tableGroup: "app"
    property string filterText: ""
    property string recordingId: ""
    property string recordingLabel: ""
    property string pendingSeq: ""
    property string conflictId: ""
    property string conflictLabel: ""
    property var tableRows: []

    spacing: 6

    function _profileIndex(code) {
        const vals = profileCombo.values
        for (let i = 0; i < vals.length; ++i) {
            if (vals[i] === code) return i
        }
        return 0
    }

    function refreshRows() {
        const rev = ShortcutRegistry.revision
        profileCombo.currentIndex = _profileIndex(ShortcutRegistry.activeProfile)
        tableRows = ShortcutRegistry.entriesForTable(root.tableGroup, root.filterText)
        void rev
    }

    function cancelRecording() {
        recordingId = ""
        recordingLabel = ""
        pendingSeq = ""
        conflictId = ""
        conflictLabel = ""
    }

    function startRecording(actionId, label) {
        pendingSeq = ""
        conflictId = ""
        conflictLabel = ""
        recordingId = actionId
        recordingLabel = label
        keyCapture.forceActiveFocus()
    }

    function handleCapturedKey(key, modifiers) {
        if (recordingId === "") return
        if (key === Qt.Key_Escape && modifiers === Qt.NoModifier) {
            cancelRecording()
            return
        }
        const seq = ShortcutRegistry.formatKeyEvent(key, modifiers)
        if (!seq) return
        const check = ShortcutRegistry.checkConflict(recordingId, seq)
        if (check && check.hasConflict) {
            if (check.conflictId === "__reserved__") {
                root._showError("\"" + seq + "\" is reserved for built-in canvas handling and cannot be reassigned.")
                cancelRecording()
                return
            }
            pendingSeq = seq
            conflictId = check.conflictId || ""
            conflictLabel = check.conflictLabel || check.conflictId || ""
            Qt.callLater(function() { if (reassignBtn.visible) reassignBtn.forceActiveFocus() })
            return
        }
        if (!ShortcutRegistry.assignBinding(recordingId, seq, false)) {
            root._showError(ShortcutRegistry.lastError || "Could not save shortcut binding.")
        }
        cancelRecording()
    }

    function _showError(msg) {
        if (root.win && root.win.messageDialogsGroup && root.win.messageDialogsGroup.workerErrorDialog) {
            root.win.messageDialogsGroup.workerErrorDialog.errorText = msg
            root.win.messageDialogsGroup.workerErrorDialog.severe = false
            root.win.messageDialogsGroup.workerErrorDialog.open()
        }
    }

    Component.onCompleted: refreshRows()
    onVisibleChanged: { if (!visible) cancelRecording() }
    onTableGroupChanged: { cancelRecording(); refreshRows() }
    onFilterTextChanged: refreshRows()

    Connections {
        target: ShortcutRegistry
        function onShortcutsChanged() { root.refreshRows() }
    }

    FileDialog {
        id: exportKeymapDialog
        title: "Export Keyboard Shortcuts"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: ["QtSketch Keymap (*.json)"]
        onAccepted: {
            if (!ShortcutRegistry.exportKeymapToFile(selectedFile)) {
                root._showError(ShortcutRegistry.lastError || "Could not export keymap.")
            }
        }
    }

    FileDialog {
        id: importKeymapDialog
        title: "Import Keyboard Shortcuts"
        fileMode: FileDialog.OpenFile
        nameFilters: ["QtSketch Keymap (*.json)", "All files (*)"]
        onAccepted: {
            if (!ShortcutRegistry.importKeymapFromFile(selectedFile)) {
                root._showError(ShortcutRegistry.lastError || "Could not import keymap.")
            }
        }
    }

    // Active key-capture sink when a shortcut pill is clicked (must remain visible to accept focus).
    Item {
        id: keyCapture
        Layout.preferredWidth: 0
        Layout.preferredHeight: 0
        Layout.maximumWidth: 0
        Layout.maximumHeight: 0
        focus: root.visible && root.recordingId !== "" && root.pendingSeq === ""
        Keys.onShortcutOverride: (event) => {
            if (root.visible && root.recordingId !== "" && root.pendingSeq === "") event.accepted = true
        }
        Keys.onPressed: (event) => {
            if (!root.visible || root.recordingId === "" || root.pendingSeq !== "") return
            event.accepted = true
            root.handleCapturedKey(event.key, event.modifiers)
        }
    }

    Text {
        text: "Keyboard Shortcuts"
        color: Theme.textPrimary
        font { family: Theme.fontFamily; pixelSize: Theme.fontSizeHeadline; weight: Font.DemiBold }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Label { text: "Profile:" }
        ComboBox {
            id: profileCombo
            Layout.preferredWidth: 190
            implicitHeight: 28
            topPadding: 3
            bottomPadding: 3
            readonly property var values: ["default", "chemdraw", "marvin"]
            model: ["QtSketch Default", "ChemDraw Classic", "MarvinSketch"]
            currentIndex: root._profileIndex(ShortcutRegistry.activeProfile)
            onActivated: {
                root.cancelRecording()
                if (!ShortcutRegistry.selectProfile(values[currentIndex])) {
                    profileCombo.currentIndex = root._profileIndex(ShortcutRegistry.activeProfile)
                    root._showError(ShortcutRegistry.lastError || "Could not save shortcut profile.")
                }
            }
        }
        Button {
            text: "Reset Profile"
            implicitHeight: 28
            topPadding: 3
            bottomPadding: 3
            onClicked: {
                root.cancelRecording()
                if (!ShortcutRegistry.resetProfile()) {
                    root._showError(ShortcutRegistry.lastError || "Could not reset shortcut profile.")
                }
            }
        }
        Item { Layout.fillWidth: true }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        SegmentedControl {
            model: ["App & Tool Shortcuts", "Chemical Hover Hotkeys"]
            currentValue: root.tableGroup === "app" ? "App & Tool Shortcuts" : "Chemical Hover Hotkeys"
            onValueSelected: (val) => {
                root.tableGroup = (val === "App & Tool Shortcuts") ? "app" : "chem"
            }
        }

        Item { Layout.fillWidth: true }

        TextField {
            id: searchField
            Layout.preferredWidth: 190
            implicitHeight: 28
            topPadding: 3
            bottomPadding: 3
            placeholderText: "Search actions or keys\u2026"
            text: root.filterText
            onTextEdited: root.filterText = text
        }
    }

    // Recording hint banner
    Rectangle {
        Layout.fillWidth: true
        visible: root.recordingId !== "" && root.pendingSeq === ""
        implicitHeight: recLabel.implicitHeight + 12
        radius: Theme.radiusControl
        color: Theme.accentLight
        border.color: Theme.accent
        border.width: 1

        RowLayout {
            anchors.fill: parent
            anchors.margins: 6
            spacing: 8
            Text {
                id: recLabel
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                text: "Press a key combination for \"" + root.recordingLabel + "\" (Esc to cancel)..."
                color: Theme.textPrimary
                font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
            }
            Button { text: "Cancel"; onClicked: root.cancelRecording() }
        }
    }

    // Conflict warning banner
    Rectangle {
        Layout.fillWidth: true
        visible: root.pendingSeq !== "" && root.conflictId !== ""
        implicitHeight: conflictRow.implicitHeight + 12
        radius: Theme.radiusControl
        color: Theme.paneBackground
        border.color: Theme.caution
        border.width: 1

        RowLayout {
            id: conflictRow
            anchors.fill: parent
            anchors.margins: 6
            spacing: 8
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                text: "\"" + Theme.formatShortcut(root.pendingSeq) + "\" is already bound to \"" + root.conflictLabel + "\"."
                color: Theme.caution
                font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption; bold: true }
            }
            Button {
                id: reassignBtn
                text: "Reassign"
                highlighted: true
                onClicked: {
                    if (!ShortcutRegistry.assignBinding(root.recordingId, root.pendingSeq, true)) {
                        root._showError(ShortcutRegistry.lastError || "Could not reassign shortcut binding.")
                    }
                    root.cancelRecording()
                }
            }
            Button { text: "Cancel"; onClicked: root.cancelRecording() }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 190
        radius: Theme.radiusControl
        color: Theme.surface
        border.color: Theme.outline
        border.width: 1
        clip: true

        ListView {
            id: shortcutsList
            anchors.fill: parent
            anchors.margins: 4
            clip: true
            spacing: 2
            model: root.tableRows
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            delegate: Rectangle {
                id: rowRect
                required property var modelData
                width: shortcutsList.width
                height: 28
                radius: Theme.radiusControl
                color: root.recordingId === modelData.id ? Theme.accentLight : "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 6
                    anchors.rightMargin: 6
                    spacing: 8

                    Rectangle {
                        Layout.preferredWidth: 74
                        implicitHeight: 20
                        radius: 4
                        color: Theme.paneBackground
                        border.color: Theme.outline
                        border.width: 1
                        Text {
                            anchors.centerIn: parent
                            textFormat: Text.PlainText
                            text: rowRect.modelData.scopeBadge
                            color: Theme.textSecondary
                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        text: rowRect.modelData.label
                        color: Theme.textPrimary
                        font { family: Theme.fontFamily; pixelSize: Theme.fontSizeLabel }
                    }

                    T.AbstractButton {
                        id: keyBtn
                        Layout.preferredWidth: 112
                        implicitHeight: 22
                        hoverEnabled: true
                        focusPolicy: Qt.TabFocus
                        Accessible.role: Accessible.Button
                        Accessible.name: rowRect.modelData.label + ": " + (rowRect.modelData.sequence || "Unbound")
                        Keys.onReturnPressed: clicked()
                        Keys.onSpacePressed: clicked()
                        onClicked: root.startRecording(rowRect.modelData.id, rowRect.modelData.label)
                        background: Rectangle {
                            radius: Theme.radiusControl
                            color: root.recordingId === rowRect.modelData.id
                                ? Theme.accentLight
                                : (keyBtn.hovered ? Theme.hover : Theme.paneBackground)
                            border.color: root.recordingId === rowRect.modelData.id ? Theme.accent : Theme.outline
                            border.width: 1
                        }
                        contentItem: Text {
                            textFormat: Text.PlainText
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            text: root.recordingId === rowRect.modelData.id
                                ? "Press key\u2026"
                                : (rowRect.modelData.sequence ? Theme.formatShortcut(rowRect.modelData.sequence) : "(Unbound)")
                            color: rowRect.modelData.sequence ? Theme.textPrimary : Theme.textTertiary
                            font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                        }
                        FocusRing {
                            anchors.fill: parent
                            visible: keyBtn.activeFocus
                            radius: Theme.radiusControl
                        }
                    }

                    Button {
                        text: "Clear"
                        implicitWidth: 58
                        implicitHeight: 22
                        topPadding: 1
                        bottomPadding: 1
                        leftPadding: 8
                        rightPadding: 8
                        enabled: rowRect.modelData.sequence !== ""
                        onClicked: {
                            root.cancelRecording()
                            if (!ShortcutRegistry.assignBinding(rowRect.modelData.id, "", false)) {
                                root._showError(ShortcutRegistry.lastError || "Could not clear shortcut binding.")
                            }
                        }
                    }

                    Button {
                        text: "Reset"
                        implicitWidth: 58
                        implicitHeight: 22
                        topPadding: 1
                        bottomPadding: 1
                        leftPadding: 8
                        rightPadding: 8
                        enabled: rowRect.modelData.isModified
                        onClicked: {
                            root.cancelRecording()
                            if (!ShortcutRegistry.resetKey(rowRect.modelData.id)) {
                                const defSeq = rowRect.modelData.defaultSequence
                                const check = defSeq ? ShortcutRegistry.checkConflict(rowRect.modelData.id, defSeq) : null
                                if (check && check.hasConflict && check.conflictId !== "__reserved__") {
                                    root.recordingId = rowRect.modelData.id
                                    root.recordingLabel = rowRect.modelData.label
                                    root.pendingSeq = defSeq
                                    root.conflictId = check.conflictId || ""
                                    root.conflictLabel = check.conflictLabel || check.conflictId || ""
                                    Qt.callLater(function() { if (reassignBtn.visible) reassignBtn.forceActiveFocus() })
                                } else {
                                    root._showError(ShortcutRegistry.lastError || "Could not reset shortcut binding.")
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        textFormat: Text.PlainText
        text: "Hover-atom and hover-bond hotkeys automatically take precedence over bare-letter tool switches (S, B, H, E) when pointing at an atom or bond. Carboxylic acid (COOH) inserts template CO2H."
        color: Theme.textSecondary
        font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Button { text: "Import Keymap\u2026"; implicitHeight: 28; topPadding: 3; bottomPadding: 3; onClicked: importKeymapDialog.open() }
        Button { text: "Export Keymap\u2026"; implicitHeight: 28; topPadding: 3; bottomPadding: 3; onClicked: exportKeymapDialog.open() }
        Item { Layout.fillWidth: true }
    }
}
