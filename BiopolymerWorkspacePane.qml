import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Sketch.App
import "js/BiopolymerUi.js" as BiopolymerUi

Rectangle {
    id: root
    property var sketch: null
    property var win: null
    property var bio: sketch ? sketch.bio : null
    property int viewMode: 0 // 0 = Sequence, 1 = Building Blocks
    property bool drawerOpen: false
    property bool newChainOpen: false
    property string editStatus: ""
    property bool editStatusError: false
    property int focusedIndex: -1

    color: Theme.surface
    border.color: Theme.outline
    border.width: 1
    implicitHeight: mainCol.implicitHeight + 12

    signal closeRequested()
    signal importCommitted(string mode, var sourceUrl, int newTabId)

    function openDrawerTab(tabName) {
        drawerOpen = true
        ioDrawer.openTab(tabName)
    }

    function openImportDraft(text, formatName, fallbackType, sourceUrl) {
        drawerOpen = true
        ioDrawer.setDraft(text, formatName, fallbackType, sourceUrl)
    }

    function restoreFocusToPos(pos1Based) {
        if (!bio || pos1Based < 1) {
            focusedIndex = -1
            return
        }
        focusedIndex = pos1Based - 1
        seqGrid.currentIndex = focusedIndex
        seqGrid.positionViewAtIndex(focusedIndex, GridView.Contain)
        seqGrid.forceActiveFocus()
    }

    readonly property var badge: BiopolymerUi.statusBadge(
        bio ? bio.hasBiopolymer : false,
        bio ? bio.isFullyValid : true,
        bio ? bio.activeChainValid : false,
        bio ? bio.validationIssues.length : 0)

    ColumnLayout {
        id: mainCol
        anchors.fill: parent
        anchors.margins: 6
        spacing: 6

        // ── Header toolbar ────────────────────────────────────────────────────
        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Label {
                text: "Biopolymer"
                font.pixelSize: 12
                font.bold: true
                color: Theme.textPrimary
            }

            ComboBox {
                id: chainCombo
                Layout.preferredWidth: 150
                font.pixelSize: 11
                enabled: !!(root.bio && root.bio.chains.length > 0)
                model: root.bio ? root.bio.chains : []
                textRole: "name"
                valueRole: "chainId"
                currentIndex: {
                    if (!root.bio) return -1
                    const arr = root.bio.chains
                    for (let i = 0; i < arr.length; ++i) {
                        if (arr[i].chainId === root.bio.activeChainId) return i
                    }
                    return -1
                }
                onActivated: function(idx) {
                    if (root.bio && idx >= 0 && idx < root.bio.chains.length) {
                        root.bio.activeChainId = root.bio.chains[idx].chainId
                    }
                }
            }

            Button {
                text: "+ Chain"
                font.pixelSize: 11
                onClicked: root.newChainOpen = !root.newChainOpen
            }

            // Direction indicator (N->C or 5'->3')
            Rectangle {
                visible: !!(root.bio && root.bio.activeDirectionLabel.length > 0)
                color: Theme.background
                border.color: Theme.outline
                radius: 3
                implicitHeight: 22
                implicitWidth: dirLbl.implicitWidth + 12
                Label {
                    id: dirLbl
                    anchors.centerIn: parent
                    font.pixelSize: 11
                    color: Theme.textPrimary
                    text: root.bio ? (root.bio.activePolymerType + " " + root.bio.activeDirectionLabel) : ""
                }
            }

            // Icon + text + color status badge
            Rectangle {
                radius: 3
                implicitHeight: 22
                implicitWidth: statusRow.implicitWidth + 12
                color: {
                    if (root.badge.tone === "success") return Theme.isDark ? "#173823" : "#dff6dd"
                    if (root.badge.tone === "warning") return Theme.isDark ? "#3d2f0b" : "#fff4ce"
                    if (root.badge.tone === "error") return Theme.isDark ? "#44191e" : "#fde7e9"
                    return Theme.background
                }
                border.color: {
                    if (root.badge.tone === "success") return Theme.isDark ? "#2ea043" : "#107c10"
                    if (root.badge.tone === "warning") return Theme.isDark ? "#d29922" : "#8a6d3b"
                    if (root.badge.tone === "error") return Theme.isDark ? "#e03e2d" : "#a4262c"
                    return Theme.outline
                }
                RowLayout {
                    id: statusRow
                    anchors.centerIn: parent
                    spacing: 4
                    Label {
                        font.pixelSize: 11
                        font.bold: true
                        text: root.badge.icon
                        color: root.badge.tone === "error" ? (Theme.isDark ? "#ff8b8b" : "#a4262c")
                             : root.badge.tone === "warning" ? (Theme.isDark ? "#f2cc60" : "#8a6d3b")
                             : root.badge.tone === "success" ? (Theme.isDark ? "#56d364" : "#107c10") : Theme.textSecondary
                    }
                    Label {
                        font.pixelSize: 11
                        text: root.badge.text
                        color: root.badge.tone === "error" ? (Theme.isDark ? "#ffdcd7" : "#6e1418")
                             : root.badge.tone === "warning" ? (Theme.isDark ? "#fae17d" : "#5c4813")
                             : root.badge.tone === "success" ? (Theme.isDark ? "#aff5b4" : "#0b5310") : Theme.textPrimary
                    }
                }
            }

            SegmentedControl {
                model: ["Sequence", "Blocks"]
                currentValue: root.viewMode === 0 ? "Sequence" : "Blocks"
                onValueSelected: function(val) { root.viewMode = (val === "Blocks") ? 1 : 0 }
            }

            TextField {
                id: goToField
                Layout.preferredWidth: 74
                font.pixelSize: 11
                placeholderText: "Go to #"
                validator: IntValidator { bottom: 1 }
                onAccepted: {
                    if (!root.bio) return
                    const idx = root.bio.goToPosition(parseInt(text, 10))
                    if (idx >= 0) root.restoreFocusToPos(idx + 1)
                }
            }

            Item { Layout.fillWidth: true }

            Button {
                text: "Import / Export"
                font.pixelSize: 11
                checked: root.drawerOpen
                onClicked: {
                    root.drawerOpen = !root.drawerOpen
                    if (root.drawerOpen) ioDrawer.openTab(ioDrawer.activeTab)
                }
            }

            Button {
                text: "\u00d7"
                implicitWidth: 26
                font.pixelSize: 12
                Accessible.name: "Close Biopolymer Workspace"
                onClicked: root.closeRequested()
            }
        }

        // ── Inline + Chain creator ────────────────────────────────────────────
        RowLayout {
            visible: root.newChainOpen
            Layout.fillWidth: true
            spacing: 6
            Label { text: "Name:"; font.pixelSize: 11; color: Theme.textSecondary }
            TextField { id: newChainName; Layout.preferredWidth: 90; font.pixelSize: 11; text: "A" }
            ComboBox { id: newChainType; model: ["Peptide", "DNA", "RNA"]; Layout.preferredWidth: 90; font.pixelSize: 11 }
            TextField {
                id: newChainSeq
                Layout.fillWidth: true
                font.pixelSize: 11
                font.family: Theme.fontMono
                placeholderText: "e.g. ACDEF or ACGT"
            }
            Button {
                text: "Create"
                font.pixelSize: 11
                onClicked: {
                    if (!root.bio) return
                    const r = root.bio.createChainWithSequence(newChainName.text, newChainType.currentText, newChainSeq.text)
                    if (r.ok) {
                        root.editStatusError = false
                        root.editStatus = "Created chain " + newChainName.text
                        newChainSeq.text = ""
                        root.newChainOpen = false
                        root.restoreFocusToPos(r.focusPos)
                    } else {
                        root.editStatusError = true
                        root.editStatus = r.error || "Create chain failed."
                    }
                }
            }
        }

        // ── Main split: sequence grid + drawer | right inspector & M3 edit ────
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 6

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 64
                    color: Theme.background
                    border.color: seqGrid.activeFocus ? Theme.accent : Theme.outline
                    border.width: 1
                    radius: 4
                    clip: true

                    FocusRing {
                        anchors.fill: parent
                        visible: seqGrid.activeFocus
                    }

                    Label {
                        anchors.centerIn: parent
                        visible: !root.bio || !root.bio.hasBiopolymer
                        font.pixelSize: 12
                        color: Theme.textSecondary
                        text: "No biopolymer chains yet. Click + Chain or Import / Export."
                    }

                    GridView {
                        id: seqGrid
                        anchors.fill: parent
                        anchors.margins: 8
                        clip: true
                        reuseItems: true
                        activeFocusOnTab: true
                        focus: true
                        model: root.bio ? root.bio.residueModel : null

                        readonly property int cardWidth: root.viewMode === 0 ? 34 : 62
                        readonly property int cardHeight: root.viewMode === 0 ? 40 : 48
                        readonly property int hGap: root.viewMode === 0 ? 4 : 10
                        cellWidth: cardWidth + hGap
                        cellHeight: cardHeight + 8
                        readonly property int cols: Math.max(1, Math.floor(width / cellWidth))

                        Keys.onPressed: function(event) {
                            if (!root.bio || count <= 0) return
                            let keyName = ""
                            if (event.key === Qt.Key_Left) keyName = "Left"
                            else if (event.key === Qt.Key_Right) keyName = "Right"
                            else if (event.key === Qt.Key_Up) keyName = "Up"
                            else if (event.key === Qt.Key_Down) keyName = "Down"
                            else if (event.key === Qt.Key_Home) keyName = "Home"
                            else if (event.key === Qt.Key_End) keyName = "End"

                            if (keyName.length > 0) {
                                const cur = (seqGrid.currentIndex >= 0 && seqGrid.currentIndex < count)
                                    ? seqGrid.currentIndex
                                    : ((root.focusedIndex >= 0 && root.focusedIndex < count) ? root.focusedIndex : 0)
                                const next = BiopolymerUi.navigateGrid2D(cur, count, cols, keyName)
                                root.focusedIndex = next
                                seqGrid.currentIndex = next
                                seqGrid.positionViewAtIndex(next, GridView.Contain)
                                root.bio.selectPosition(next + 1, !!(event.modifiers & Qt.ShiftModifier), false)
                                event.accepted = true
                            } else if (event.key === Qt.Key_Delete || event.key === Qt.Key_Backspace) {
                                const res = root.bio.deleteSelectedRange()
                                if (res.ok) {
                                    root.editStatusError = false
                                    root.editStatus = "Deleted selection."
                                    root.restoreFocusToPos(res.focusPos)
                                } else {
                                    root.editStatusError = true
                                    root.editStatus = res.error || "Delete failed."
                                }
                                event.accepted = true
                            }
                        }

                        delegate: Item {
                            id: cellWrap
                            required property int index
                            required property int residueId
                            required property int position
                            required property string symbol
                            required property string alias
                            required property string polymerType
                            required property bool isValid
                            required property bool isSelected
                            required property bool isAnchor
                            required property int atomCount

                            width: seqGrid.cellWidth
                            height: seqGrid.cellHeight

                            // Horizontal backbone connector ONLY between same-row adjacent cells (no diagonal wrap!)
                            Rectangle {
                                visible: root.viewMode === 1 &&
                                         BiopolymerUi.isSameRowAdjacent(cellWrap.index, cellWrap.index + 1, seqGrid.cols) &&
                                         cellWrap.index + 1 < seqGrid.count
                                x: seqGrid.cardWidth
                                y: Math.round(seqGrid.cardHeight / 2) - 1
                                width: seqGrid.hGap
                                height: 2
                                color: Theme.textSecondary
                            }

                            Rectangle {
                                id: cellCard
                                width: seqGrid.cardWidth
                                height: seqGrid.cardHeight
                                radius: 4
                                color: {
                                    if (!cellWrap.isValid) return Theme.isDark ? "#44191E" : "#FDE7E9"
                                    if (cellWrap.isSelected) return Theme.accent
                                    return cellWrap.polymerType === "PEPTIDE" ? Theme.surface : (Theme.isDark ? "#1E2F42" : "#EEF4FB")
                                }
                                Behavior on color { ColorAnimation { duration: Theme.selectionFeedbackDuration } }
                                border.color: {
                                    if (!cellWrap.isValid) return Theme.error
                                    if (cellWrap.isAnchor || cellWrap.isSelected) return Theme.accent
                                    return Theme.outline
                                }
                                border.width: (cellWrap.isAnchor || !cellWrap.isValid) ? 2 : 1

                                Column {
                                    anchors.centerIn: parent
                                    spacing: 1
                                    Label {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        font.pixelSize: 9
                                        color: cellWrap.isSelected && cellWrap.isValid ? (Theme.isDark ? "#0F1419" : "#FFFFFF") : Theme.textSecondary
                                        text: cellWrap.position
                                    }
                                    Label {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        font.pixelSize: root.viewMode === 0 ? 12 : 11
                                        font.weight: Font.DemiBold
                                        color: cellWrap.isSelected && cellWrap.isValid ? (Theme.isDark ? "#0F1419" : "#FFFFFF") : Theme.textPrimary
                                        text: root.viewMode === 0 ? cellWrap.symbol : cellWrap.alias
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: function(mouse) {
                                        if (!root.bio) return
                                        root.focusedIndex = cellWrap.index
                                        seqGrid.currentIndex = cellWrap.index
                                        seqGrid.forceActiveFocus()
                                        root.bio.selectResidueById(
                                            cellWrap.residueId,
                                            !!(mouse.modifiers & Qt.ShiftModifier),
                                            !!(mouse.modifiers & Qt.ControlModifier))
                                    }
                                }
                            }
                        }
                    }
                }

                BiopolymerImportExportDrawer {
                    id: ioDrawer
                    visible: root.drawerOpen
                    Layout.fillWidth: true
                    Layout.preferredHeight: root.drawerOpen ? Math.max(220, ioDrawer.implicitHeight) : 0
                    Layout.minimumHeight: root.drawerOpen ? Math.max(220, ioDrawer.implicitHeight) : 0
                    Behavior on Layout.preferredHeight { NumberAnimation { duration: Theme.effectiveDurationFast } }
                    sketch: root.sketch
                    onCloseRequested: root.drawerOpen = false
                    onImportedCommitted: function(mode, sourceUrl, newTabId) {
                        if (mode === "replace" && root.bio && root.bio.activeResidueCount > 0) {
                            root.restoreFocusToPos(1)
                        }
                        root.importCommitted(mode, sourceUrl, newTabId)
                    }
                }
            }

            // ── Right sidebar: M3 edit, inspector, validation & quarantined M6 ──
            Rectangle {
                Layout.preferredWidth: 318
                Layout.fillHeight: true
                color: Theme.background
                border.color: Theme.outline
                radius: 4

                ScrollView {
                    anchors.fill: parent
                    anchors.margins: 8
                    contentWidth: availableWidth

                    ColumnLayout {
                        width: parent.width
                        spacing: 6

                        // Transactional M3 editing
                        Label { text: "Edit Residues"; font.pixelSize: 11; font.bold: true; color: Theme.textPrimary }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            ComboBox {
                                id: monomerCombo
                                Layout.preferredWidth: 68
                                font.pixelSize: 11
                                model: root.bio ? root.bio.validMonomerSymbols : []
                            }
                            Button {
                                Layout.fillWidth: true
                                leftPadding: 8; rightPadding: 8
                                text: "Ins <"
                                font.pixelSize: 11
                                enabled: !!(root.bio && root.bio.canSynchronize && root.bio.anchorPosition1Based >= 1 && monomerCombo.currentText.length > 0)
                                onClicked: {
                                    const r = root.bio.insertResidueAt(root.bio.anchorPosition1Based, monomerCombo.currentText)
                                    root.editStatusError = !r.ok
                                    root.editStatus = r.ok ? ("Inserted " + monomerCombo.currentText) : (r.error || "Insert failed")
                                    if (r.ok) root.restoreFocusToPos(r.focusPos)
                                }
                            }
                            Button {
                                Layout.fillWidth: true
                                leftPadding: 8; rightPadding: 8
                                text: "Ins >"
                                font.pixelSize: 11
                                enabled: !!(root.bio && root.bio.canSynchronize && root.bio.anchorPosition1Based >= 1 && monomerCombo.currentText.length > 0)
                                onClicked: {
                                    const r = root.bio.insertResidueAt(root.bio.anchorPosition1Based + 1, monomerCombo.currentText)
                                    root.editStatusError = !r.ok
                                    root.editStatus = r.ok ? ("Inserted " + monomerCombo.currentText) : (r.error || "Insert failed")
                                    if (r.ok) root.restoreFocusToPos(r.focusPos)
                                }
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            Button {
                                Layout.fillWidth: true
                                leftPadding: 8; rightPadding: 8
                                text: "Append"
                                font.pixelSize: 11
                                enabled: !!(root.bio && root.bio.canSynchronize && monomerCombo.currentText.length > 0)
                                onClicked: {
                                    const r = root.bio.insertResidueAt(root.bio.activeResidueCount + 1, monomerCombo.currentText)
                                    root.editStatusError = !r.ok
                                    root.editStatus = r.ok ? ("Appended " + monomerCombo.currentText) : (r.error || "Append failed")
                                    if (r.ok) root.restoreFocusToPos(r.focusPos)
                                }
                            }
                            Button {
                                Layout.fillWidth: true
                                leftPadding: 8; rightPadding: 8
                                text: "Replace"
                                font.pixelSize: 11
                                enabled: !!(root.bio && root.bio.canSynchronize && root.bio.selectedCount > 0 && monomerCombo.currentText.length > 0)
                                onClicked: {
                                    const r = root.bio.replaceSelectedRange(monomerCombo.currentText)
                                    root.editStatusError = !r.ok
                                    root.editStatus = r.ok ? ("Replaced with " + monomerCombo.currentText) : (r.error || "Replace failed")
                                    if (r.ok) root.restoreFocusToPos(r.focusPos)
                                }
                            }
                            Button {
                                Layout.fillWidth: true
                                leftPadding: 8; rightPadding: 8
                                text: "Delete"
                                font.pixelSize: 11
                                enabled: !!(root.bio && root.bio.canSynchronize && root.bio.selectedCount > 0)
                                onClicked: {
                                    const r = root.bio.deleteSelectedRange()
                                    root.editStatusError = !r.ok
                                    root.editStatus = r.ok ? "Deleted range" : (r.error || "Delete failed")
                                    if (r.ok) root.restoreFocusToPos(r.focusPos)
                                }
                            }
                        }

                        Label {
                            visible: root.editStatus.length > 0
                            Layout.fillWidth: true
                            font.pixelSize: 11
                            wrapMode: Text.WordWrap
                            color: root.editStatusError ? Theme.error : Theme.textSecondary
                            text: root.editStatus
                        }

                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline }

                        // Inspector
                        Label { text: "Inspector"; font.pixelSize: 11; font.bold: true; color: Theme.textPrimary }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            font.pixelSize: 11
                            color: Theme.textSecondary
                            text: {
                                if (!root.bio || !root.bio.inspectorData.hasSelection) return "Select a residue to inspect."
                                const d = root.bio.inspectorData
                                if (d.selectedCount === 1) {
                                    return d.alias + " (" + d.symbol + ") #" + d.position + " \u2022 " + d.atomCount + " atoms" +
                                           (d.isValid ? "" : ("\nInvalid: " + d.invalidityReason))
                                }
                                return d.selectedCount + " residues (" + d.rangeStart + "-" + d.rangeEnd + ") \u2022 " + d.atomCount + " atoms"
                            }
                        }

                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline }

                        // Validation issues
                        Label {
                            text: "Validation (" + (root.bio ? root.bio.validationIssues.length : 0) + ")"
                            font.pixelSize: 11
                            font.bold: true
                            color: Theme.textPrimary
                        }
                        Repeater {
                            model: root.bio ? root.bio.validationIssues : []
                            Button {
                                required property var modelData
                                Layout.fillWidth: true
                                font.pixelSize: 11
                                text: modelData.message
                                onClicked: {
                                    if (!root.bio) return
                                    root.bio.activeChainId = modelData.chainId
                                    if (modelData.position >= 1) {
                                        root.bio.selectPosition(modelData.position, false, false)
                                        root.restoreFocusToPos(modelData.position)
                                    }
                                }
                            }
                        }

                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline }

                        // Quarantined M6 controls (explicitly disabled in Release 1)
                        Label { text: "Post-Release 1 (M6)"; font.pixelSize: 11; font.bold: true; color: Theme.textSecondary }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            Button { Layout.fillWidth: true; leftPadding: 8; rightPadding: 8; text: "Terminals"; font.pixelSize: 11; enabled: false }
                            Button { Layout.fillWidth: true; leftPadding: 8; rightPadding: 8; text: "Mods"; font.pixelSize: 11; enabled: false }
                            Button { Layout.fillWidth: true; leftPadding: 8; rightPadding: 8; text: "S-S"; font.pixelSize: 11; enabled: false }
                        }
                    }
                }
            }
        }
    }
}
