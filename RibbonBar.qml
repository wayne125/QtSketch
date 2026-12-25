import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Templates as T
import "js/Selection.js" as Selection
import "js/PageSizes.js" as PageSizes
import "js/RecentFiles.js" as RecentFiles
import "components"

Rectangle {
    id: root
    required property var win
    property bool collapsed: false
    property string activeTab: "Home"
    signal toggleCollapsed()

    Layout.fillWidth: true
    implicitHeight: tabStrip.height + cardWrapper.height
    color: Theme.background

    readonly property var _tabs: ["Home", "Structure", "Reaction", "Analysis", "View"]
    readonly property bool _hasChemSel: Selection.hasChemistry(root.win ? root.win.activeSketch : null)
    readonly property bool _isBusy: !!(root.win && (root.win.isProcessing || root.win._annotationBatch !== null))
    readonly property bool _hasBatch: !!(root.win && root.win._annotationBatch !== null)

    onActiveTabChanged: {
        ribbonFlick.contentX = 0
    }

    component GroupDivider: Rectangle {
        Layout.preferredWidth: 1
        Layout.fillHeight: true
        Layout.topMargin: root.collapsed ? 7 : 6
        Layout.bottomMargin: root.collapsed ? 7 : 6
        color: Theme.outline
    }

    component RibbonGroup: ColumnLayout {
        id: grp
        property string title: ""
        default property alias body: grpRow.data
        Layout.fillHeight: true
        spacing: 2

        RowLayout {
            id: grpRow
            Layout.fillHeight: true
            Layout.alignment: Qt.AlignVCenter | Qt.AlignHCenter
            spacing: 2
        }

        Text {
            visible: !root.collapsed && grp.title !== ""
            Layout.alignment: Qt.AlignHCenter
            Layout.bottomMargin: 1
            textFormat: Text.PlainText
            text: grp.title
            color: Theme.textSecondary
            font { pixelSize: 10; family: Theme.fontFamily }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ── Top Ribbon Tab Strip ──────────────────────────────────────────────
        Item {
            id: tabStrip
            Layout.fillWidth: true
            height: 30

            RowLayout {
                anchors {
                    fill: parent
                    leftMargin: 8
                    rightMargin: 12
                }
                spacing: 2

                // Non-Windows Quick Access Toolbar (Save / Undo / Redo)
                RowLayout {
                    visible: !Theme.isWindows
                    Layout.alignment: Qt.AlignVCenter
                    Layout.rightMargin: 4
                    spacing: 2
                    IconCell {
                        iconSource: "icons/save.svg"
                        tip: "Save (" + Theme.formatShortcut("Ctrl+S") + ")"
                        cellWidth: 26
                        cellHeight: 26
                        iconSize: 14
                        enabled: !!(root.win && root.win.activeSketch)
                        onClicked: root.win.saveActive(false)
                    }
                    IconCell {
                        iconSource: "icons/undo.svg"
                        tip: "Undo (" + Theme.formatShortcut("Ctrl+Z") + ")"
                        cellWidth: 26
                        cellHeight: 26
                        iconSize: 14
                        enabled: !!(root.win && root.win.activeCanvas && root.win.activeCanvas.canUndo)
                        onClicked: if (root.win.activeCanvas) root.win.activeCanvas.undo()
                    }
                    IconCell {
                        iconSource: "icons/redo.svg"
                        tip: "Redo (" + Theme.formatShortcut("Ctrl+Y") + ")"
                        cellWidth: 26
                        cellHeight: 26
                        iconSize: 14
                        enabled: !!(root.win && root.win.activeCanvas && root.win.activeCanvas.canRedo)
                        onClicked: if (root.win.activeCanvas) root.win.activeCanvas.redo()
                    }
                }

                // File backstage dropdown trigger
                T.AbstractButton {
                    id: fileTabBtn
                    implicitWidth: fileTabText.implicitWidth + 24
                    implicitHeight: 28
                    hoverEnabled: true
                    focusPolicy: Qt.TabFocus
                    Accessible.role: Accessible.ButtonMenu
                    Accessible.name: "File"
                    Accessible.onPressAction: if (enabled) clicked()
                    Keys.onReturnPressed: if (enabled) clicked()
                    Keys.onEnterPressed: if (enabled) clicked()
                    Keys.onDownPressed: if (enabled && !filePopup.opened) filePopup.open()
                    onClicked: filePopup.opened ? filePopup.close() : filePopup.open()

                    background: Rectangle {
                        radius: Theme.radiusControl
                        color: filePopup.opened ? Theme.selected : (fileTabBtn.hovered ? Theme.hover : "transparent")
                    }
                    contentItem: Text {
                        id: fileTabText
                        text: "File"
                        color: Theme.textPrimary
                        font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily }
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }

                    FocusRing {
                        anchors.fill: parent
                        visible: fileTabBtn.activeFocus
                        radius: Theme.radiusControl
                    }

                    Popup {
                        id: filePopup
                        y: fileTabBtn.height + 2
                        x: 0
                        padding: 4
                        focus: true
                        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                        function _menuItems() {
                            const out = []
                            const ch = filePopupCol.children
                            for (let i = 0; i < ch.length; ++i) {
                                if (ch[i] && typeof ch[i].triggered === "function" && ch[i].visible && ch[i].enabled) {
                                    out.push(ch[i])
                                }
                            }
                            return out
                        }
                        onOpened: {
                            const items = _menuItems()
                            if (items.length > 0) items[0].forceActiveFocus()
                        }
                        onClosed: {
                            fileTabBtn.forceActiveFocus()
                        }
                        background: Rectangle {
                            color: Theme.surface
                            border.color: Theme.outline
                            border.width: 1
                            radius: Theme.radiusSurface
                        }
                        contentItem: ColumnLayout {
                            id: filePopupCol
                            spacing: 2
                            function close() { filePopup.close() }
                            function _moveFocus(step) {
                                const items = filePopup._menuItems()
                                if (items.length === 0) return
                                let idx = -1
                                for (let i = 0; i < items.length; ++i) {
                                    if (items[i].activeFocus) { idx = i; break }
                                }
                                const next = idx < 0 ? (step > 0 ? 0 : items.length - 1) : (idx + step + items.length) % items.length
                                items[next].forceActiveFocus()
                            }
                            Keys.onDownPressed: _moveFocus(1)
                            Keys.onUpPressed: _moveFocus(-1)
                            MenuItemRow { text: "New Document"; onTriggered: DocumentManager.addDocument() }
                            MenuItemRow { text: "Open…"; iconSource: "open.svg"; onTriggered: root.win.openDialog.open() }
                            MenuItemRow { text: "Save"; iconSource: "save.svg"; shortcutHint: "Ctrl+S"; onTriggered: root.win.saveActive(false) }
                            MenuItemRow { text: "Save As…"; iconSource: "save.svg"; onTriggered: root.win.saveActive(true) }
                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6; visible: recentRepeater.count > 0 }
                            Repeater {
                                id: recentRepeater
                                model: root.win && root.win.uiSettings ? RecentFiles.parse(root.win.uiSettings.recentFiles) : []
                                MenuItemRow {
                                    text: RecentFiles.displayName(modelData)
                                    iconSource: "open.svg"
                                    onTriggered: root.win.loadFromFile(Qt.url(modelData))
                                }
                            }
                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
                            MenuItemRow { text: "Load from SMILES…"; iconSource: "smiles_in.svg"; onTriggered: root.win.smilesDialog.open() }
                            MenuItemRow { text: "Load from InChI…"; iconSource: "smiles_in.svg"; onTriggered: root.win.inchiLoadDialog.open() }
                            MenuItemRow { text: "Name → Structure…"; iconSource: "name-to-structure.svg"; onTriggered: root.win.openNameToStructure() }
                            MenuItemRow { text: "Biopolymer…"; iconSource: "biopolymer.svg"; onTriggered: root.win.biopolymerDialog.open() }
                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
                            MenuItemRow { text: "Export as PDF…"; iconSource: "file-thumbnail.svg"; onTriggered: root.win.printToPdf() }
                            MenuItemRow { text: "Export Reaction Scheme (Grid)…"; iconSource: "file-thumbnail.svg"; onTriggered: root.win.gridSaveDialog.open() }
                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
                            MenuItemRow { text: "Keyboard Shortcuts"; onTriggered: root.win.taskDialogsGroup.shortcutsDialog.open() }
                            MenuItemRow { text: "Clear Canvas"; iconSource: "clear.svg"; enabled: !!(root.win && root.win.activeCanvas) && !root._isBusy; onTriggered: if (root.win.activeCanvas) root.win.activeCanvas.clearCanvas() }
                        }
                    }
                }

                // Category Ribbon Tabs
                Repeater {
                    id: tabRepeater
                    model: root._tabs
                    delegate: T.AbstractButton {
                        id: tabBtn
                        required property string modelData
                        required property int index
                        readonly property bool isActive: root.activeTab === modelData
                        implicitWidth: tabLabel.implicitWidth + 24
                        implicitHeight: 28
                        hoverEnabled: true
                        focusPolicy: Qt.TabFocus
                        Accessible.role: Accessible.PageTab
                        Accessible.name: modelData
                        Accessible.checkable: true
                        Accessible.checked: tabBtn.isActive
                        Accessible.onPressAction: if (enabled) clicked()
                        Keys.onReturnPressed: if (enabled) clicked()
                        Keys.onEnterPressed: if (enabled) clicked()
                        Keys.onLeftPressed: {
                            const prevIdx = (tabBtn.index - 1 + root._tabs.length) % root._tabs.length
                            root.activeTab = root._tabs[prevIdx]
                            const prevItem = tabRepeater.itemAt(prevIdx)
                            if (prevItem) prevItem.forceActiveFocus()
                        }
                        Keys.onRightPressed: {
                            const nextIdx = (tabBtn.index + 1) % root._tabs.length
                            root.activeTab = root._tabs[nextIdx]
                            const nextItem = tabRepeater.itemAt(nextIdx)
                            if (nextItem) nextItem.forceActiveFocus()
                        }

                        onClicked: root.activeTab = modelData
                        onDoubleClicked: {
                            if (root.activeTab === modelData) root.toggleCollapsed()
                        }

                        background: Rectangle {
                            radius: Theme.radiusControl
                            color: tabBtn.hovered && !tabBtn.isActive ? Theme.hover : "transparent"
                        }

                        FocusRing {
                            anchors.fill: parent
                            visible: tabBtn.activeFocus
                            radius: Theme.radiusControl
                        }

                        contentItem: Item {
                            Text {
                                id: tabLabel
                                anchors.centerIn: parent
                                text: tabBtn.modelData
                                color: Theme.textPrimary
                                font {
                                    pixelSize: Theme.fontSizeLabel
                                    bold: tabBtn.isActive
                                    family: Theme.fontFamily
                                }
                            }
                            Rectangle {
                                visible: tabBtn.isActive
                                width: Math.max(20, tabLabel.implicitWidth)
                                height: 2.5
                                radius: 1.25
                                color: Theme.accent
                                anchors {
                                    horizontalCenter: parent.horizontalCenter
                                    bottom: parent.bottom
                                    bottomMargin: 1
                                }
                            }
                        }
                    }
                }

                Item { Layout.fillWidth: true }
            }
        }

        // ── Floating Rounded Ribbon Card ──────────────────────────────────────
        Item {
            id: cardWrapper
            Layout.fillWidth: true
            height: (root.collapsed ? Theme.ribbonSingleLineHeight : Theme.ribbonExpandedHeight) + 6

            // Soft bottom elevation strip (Office floating card feel)
            Rectangle {
                anchors {
                    fill: ribbonCard
                    topMargin: 2
                    bottomMargin: -2
                }
                radius: Theme.radiusSurface
                color: Theme.cardShadow
            }

            Rectangle {
                id: ribbonCard
                anchors {
                    top: parent.top
                    left: parent.left
                    right: parent.right
                    leftMargin: 8
                    rightMargin: 8
                    bottom: parent.bottom
                    bottomMargin: 6
                }
                radius: Theme.radiusSurface
                color: Theme.surface
                border.color: Theme.outline
                border.width: 1

                RowLayout {
                    anchors {
                        fill: parent
                        leftMargin: 8
                        rightMargin: 6
                        topMargin: root.collapsed ? 4 : 4
                        bottomMargin: root.collapsed ? 4 : 2
                    }
                    spacing: 4

                    Flickable {
                        id: ribbonFlick
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        contentHeight: height
                        contentWidth: {
                            if (root.activeTab === "Home") return homeRow.implicitWidth
                            if (root.activeTab === "Structure") return structureRow.implicitWidth
                            if (root.activeTab === "Reaction") return reactionRow.implicitWidth
                            if (root.activeTab === "Analysis") return analysisRow.implicitWidth
                            if (root.activeTab === "View") return viewRow.implicitWidth
                            return 0
                        }
                        boundsBehavior: Flickable.StopAtBounds
                        interactive: contentWidth > width
                        onWidthChanged: contentX = Math.max(0, Math.min(contentX, Math.max(0, contentWidth - width)))
                        onContentWidthChanged: contentX = Math.max(0, Math.min(contentX, Math.max(0, contentWidth - width)))

                        // Mouse wheel horizontal scrolling when ribbon overflows narrow windows
                        WheelHandler {
                            enabled: ribbonFlick.contentWidth > ribbonFlick.width
                            onWheel: function(event) {
                                const delta = event.angleDelta.x !== 0 ? event.angleDelta.x : event.angleDelta.y
                                ribbonFlick.contentX = Math.max(0, Math.min(ribbonFlick.contentWidth - ribbonFlick.width, ribbonFlick.contentX - delta))
                            }
                        }

                        // ── HOME TAB: Clipboard | Arrange | Document ──────────
                        RowLayout {
                            id: homeRow
                            visible: root.activeTab === "Home"
                            height: ribbonFlick.height
                            spacing: 8

                            RibbonGroup {
                                title: "Clipboard"
                                RibbonButton {
                                    iconSource: "icons/paste.svg"
                                    label: "Paste"
                                    tip: "Paste (" + Theme.formatShortcut("Ctrl+V") + ")"
                                    compact: root.collapsed
                                    enabled: !!(root.win && root.win.activeCanvas)
                                    onClicked: if (root.win.activeCanvas) root.win.activeCanvas.pasteSelection()
                                }
                                GridLayout {
                                    columns: root.collapsed ? 3 : 1
                                    columnSpacing: 2
                                    rowSpacing: 0
                                    Layout.alignment: Qt.AlignVCenter
                                    RibbonButton {
                                        iconSource: "icons/cut.svg"
                                        label: "Cut"
                                        tip: "Cut (" + Theme.formatShortcut("Ctrl+X") + ")"
                                        compact: root.collapsed
                                        horizontalInExpanded: true
                                        enabled: !!(root.win && root.win.activeCanvas)
                                        onClicked: if (root.win.activeCanvas) root.win.activeCanvas.cutSelection()
                                    }
                                    RibbonButton {
                                        iconSource: "icons/copy.svg"
                                        label: "Copy"
                                        tip: "Copy (" + Theme.formatShortcut("Ctrl+C") + ")"
                                        compact: root.collapsed
                                        horizontalInExpanded: true
                                        enabled: !!(root.win && root.win.activeCanvas)
                                        onClicked: if (root.win.activeCanvas) root.win.activeCanvas.copySelection()
                                    }
                                    RibbonButton {
                                        id: copyAsBtn
                                        iconSource: "icons/copy_image.svg"
                                        label: "Copy As"
                                        tip: "Copy structure as image or text identifier"
                                        hasDropdown: true
                                        compact: root.collapsed
                                        horizontalInExpanded: true
                                        enabled: !!(root.win && root.win.activeCanvas)
                                        onClicked: copyAsMenu.popup(copyAsBtn, 0, copyAsBtn.height)
                                        Menu {
                                            id: copyAsMenu
                                            MenuItem { text: "Copy as Image (" + Theme.formatShortcut("Ctrl+Shift+C") + ")"; onTriggered: if (root.win.activeCanvas) root.win.activeCanvas.copyAsImage() }
                                            MenuSeparator {}
                                            MenuItem { text: "Copy SMILES" + (root._hasChemSel ? " (selection)" : ""); onTriggered: if (root.win.activeSketch) root.win.activeSketch.requestSerialize("smiles") }
                                            MenuItem { text: "Copy Canonical SMILES" + (root._hasChemSel ? " (selection)" : ""); onTriggered: if (root.win.activeSketch) root.win.activeSketch.requestSerialize("canonical_smiles") }
                                            MenuItem { text: "Copy InChI" + (root._hasChemSel ? " (selection)" : ""); onTriggered: if (root.win.activeSketch) root.win.activeSketch.requestSerialize("inchi") }
                                            MenuItem { text: "Copy InChIKey" + (root._hasChemSel ? " (selection)" : ""); onTriggered: if (root.win.activeSketch) root.win.activeSketch.requestSerialize("inchikey") }
                                            MenuItem { text: "Copy Hash" + (root._hasChemSel ? " (selection)" : ""); onTriggered: if (root.win.activeSketch) root.win.activeSketch.requestSerialize("hash") }
                                            MenuItem { text: "Copy Mass Composition" + (root._hasChemSel ? " (selection)" : ""); onTriggered: if (root.win.activeSketch) root.win.activeSketch.requestSerialize("mass_composition") }
                                            MenuItem { text: "Copy pKa Values" + (root._hasChemSel ? " (selection)" : ""); onTriggered: if (root.win.activeSketch) root.win.activeSketch.requestSerialize("pka_values") }
                                            MenuItem { text: "Copy as MOL" + (root._hasChemSel ? " (selection)" : ""); onTriggered: if (root.win.activeSketch) root.win.activeSketch.requestSerialize("copy_mol") }
                                            MenuSeparator {}
                                            MenuItem { text: "Save Selection as Template…"; enabled: Selection.hasAtoms(root.win.activeSketch, 1); onTriggered: root.win.saveSelectionAsTemplate() }
                                        }
                                    }
                                }
                            }

                            GroupDivider {}

                            RibbonGroup {
                                title: "Arrange"
                                RibbonButton {
                                    id: alignBtn
                                    iconSource: "icons/align.svg"
                                    label: "Align"
                                    tip: "Align selected atoms"
                                    hasDropdown: true
                                    compact: root.collapsed
                                    enabled: Selection.hasAtoms(root.win.activeSketch, 2) && !root._isBusy
                                    onClicked: alignMenu.popup(alignBtn, 0, alignBtn.height)
                                    Menu {
                                        id: alignMenu
                                        MenuItem { text: "Align left edges"; onTriggered: if (root.win.activeSketch) root.win.activeSketch.alignAtoms("left") }
                                        MenuItem { text: "Align right edges"; onTriggered: if (root.win.activeSketch) root.win.activeSketch.alignAtoms("right") }
                                        MenuItem { text: "Align top edges"; onTriggered: if (root.win.activeSketch) root.win.activeSketch.alignAtoms("top") }
                                        MenuItem { text: "Align bottom edges"; onTriggered: if (root.win.activeSketch) root.win.activeSketch.alignAtoms("bottom") }
                                    }
                                }
                                RibbonButton {
                                    id: distBtn
                                    iconSource: "icons/distribute.svg"
                                    label: "Distribute"
                                    tip: "Distribute selected atoms"
                                    hasDropdown: true
                                    compact: root.collapsed
                                    enabled: Selection.hasAtoms(root.win.activeSketch, 3) && !root._isBusy
                                    onClicked: distMenu.popup(distBtn, 0, distBtn.height)
                                    Menu {
                                        id: distMenu
                                        MenuItem { text: "Distribute horizontally"; onTriggered: if (root.win.activeSketch) root.win.activeSketch.distributeAtoms("horizontal") }
                                        MenuItem { text: "Distribute vertically"; onTriggered: if (root.win.activeSketch) root.win.activeSketch.distributeAtoms("vertical") }
                                    }
                                }
                                RibbonButton {
                                    id: rotateBtn
                                    iconSource: "icons/transform-rotate.svg"
                                    label: "Rotate"
                                    tip: "Rotate selection 90°"
                                    hasDropdown: true
                                    compact: root.collapsed
                                    enabled: Selection.hasAtoms(root.win.activeSketch, 2) && !root._isBusy
                                    onClicked: rotateMenu.popup(rotateBtn, 0, rotateBtn.height)
                                    Menu {
                                        id: rotateMenu
                                        MenuItem { text: "Rotate 90° counter-clockwise"; onTriggered: if (root.win.activeSketch) root.win.activeSketch.transformSelection("rotate_ccw") }
                                        MenuItem { text: "Rotate 90° clockwise"; onTriggered: if (root.win.activeSketch) root.win.activeSketch.transformSelection("rotate_cw") }
                                    }
                                }
                                RibbonButton {
                                    id: flipBtn
                                    iconSource: "icons/transform-flip-h.svg"
                                    label: "Flip"
                                    tip: "Flip selection"
                                    hasDropdown: true
                                    compact: root.collapsed
                                    enabled: Selection.hasAtoms(root.win.activeSketch, 2) && !root._isBusy
                                    onClicked: flipMenu.popup(flipBtn, 0, flipBtn.height)
                                    Menu {
                                        id: flipMenu
                                        MenuItem { text: "Flip horizontally"; onTriggered: if (root.win.activeSketch) root.win.activeSketch.transformSelection("flip_h") }
                                        MenuItem { text: "Flip vertically"; onTriggered: if (root.win.activeSketch) root.win.activeSketch.transformSelection("flip_v") }
                                    }
                                }
                            }

                            GroupDivider {}

                            RibbonGroup {
                                title: "Document"
                                GridLayout {
                                    columns: root.collapsed ? 3 : 2
                                    columnSpacing: 6
                                    rowSpacing: 2
                                    Layout.alignment: Qt.AlignVCenter

                                    Text {
                                        visible: !root.collapsed
                                        textFormat: Text.PlainText
                                        text: "Style"
                                        color: Theme.textSecondary
                                        font { pixelSize: 11; family: Theme.fontFamily }
                                    }
                                    ComboBox {
                                        id: drawingStyleCombo
                                        Layout.preferredWidth: root.collapsed ? 156 : 158
                                        implicitHeight: root.collapsed ? 26 : 23
                                        font { pixelSize: 11; family: Theme.fontFamily }
                                        model: StyleSheets.sheetNames
                                        enabled: !root._isBusy
                                        Accessible.name: "Drawing style"
                                        ToolTip.visible: hovered
                                        ToolTip.text: "Drawing style"
                                        onActivated: StyleSheets.applySheet(currentText)
                                    }
                                    Binding {
                                        target: drawingStyleCombo
                                        property: "currentIndex"
                                        value: Math.max(0, StyleSheets.sheetNames.indexOf(StyleSheets.currentName))
                                    }

                                    Text {
                                        visible: !root.collapsed
                                        textFormat: Text.PlainText
                                        text: "Stereo"
                                        color: Theme.textSecondary
                                        font { pixelSize: 11; family: Theme.fontFamily }
                                    }
                                    ComboBox {
                                        id: stereoFlagCombo
                                        Layout.preferredWidth: root.collapsed ? 96 : 158
                                        implicitHeight: root.collapsed ? 26 : 23
                                        font { pixelSize: 11; family: Theme.fontFamily }
                                        model: ["Absolute", "Relative"]
                                        enabled: !root._isBusy
                                        Accessible.name: "Stereo flag"
                                        ToolTip.visible: hovered
                                        ToolTip.text: "Document stereo flag"
                                        onActivated: if (root.win && root.win.activeSketch) root.win.activeSketch.setStereoFlags(currentIndex === 0 ? "abs" : "rel", 0)
                                    }
                                    Binding {
                                        target: stereoFlagCombo
                                        property: "currentIndex"
                                        value: (root.win && root.win.activeSketch && root.win.activeSketch.primitives && root.win.activeSketch.primitives.stereoFlags && root.win.activeSketch.primitives.stereoFlags.type === "rel") ? 1 : 0
                                    }

                                    Text {
                                        visible: !root.collapsed
                                        textFormat: Text.PlainText
                                        text: "Page"
                                        color: Theme.textSecondary
                                        font { pixelSize: 11; family: Theme.fontFamily }
                                    }
                                    ComboBox {
                                        id: pageSizeCombo
                                        Layout.preferredWidth: root.collapsed ? 86 : 158
                                        implicitHeight: root.collapsed ? 26 : 23
                                        font { pixelSize: 11; family: Theme.fontFamily }
                                        model: PageSizes.names()
                                        enabled: !root._isBusy
                                        displayText: root.win ? PageSizes.label(root.win.pageMm.w, root.win.pageMm.h) : currentText
                                        Accessible.name: "Page size"
                                        ToolTip.visible: hovered
                                        ToolTip.text: "Page size"
                                        onActivated: if (root.win) root.win.choosePageSize(currentText)
                                    }
                                    Binding {
                                        target: pageSizeCombo
                                        property: "currentIndex"
                                        value: root.win ? PageSizes.names().indexOf(PageSizes.nameFor(root.win.pageMm.w, root.win.pageMm.h)) : 0
                                    }
                                }
                            }
                        }

                        // ── STRUCTURE TAB: 13 buttons, exact 4 carets ─────────
                        RowLayout {
                            id: structureRow
                            visible: root.activeTab === "Structure"
                            height: ribbonFlick.height
                            spacing: 6

                            RibbonGroup {
                                title: "Clean"
                                RibbonButton {
                                    iconSource: "icons/clean.svg"
                                    label: "Clean 2D"
                                    tip: "Clean 2D" + (root._hasChemSel ? " (selection)" : "")
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: root.win.executeStructureOp("clean2d")
                                }
                                RibbonButton {
                                    iconSource: "icons/layout.svg"
                                    label: "Layout"
                                    tip: "Layout whole structure"
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: root.win.executeStructureOp("layout")
                                }
                            }

                            GroupDivider {}

                            RibbonGroup {
                                title: "Transform"
                                RibbonButton {
                                    iconSource: "icons/arom.svg"
                                    label: "Aromatize"
                                    tip: "Aromatize" + (root._hasChemSel ? " (selection)" : "")
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: root.win.executeStructureOp("aromatize")
                                }
                                RibbonButton {
                                    id: explicitHBtn
                                    iconSource: "icons/explicit-hydrogens.svg"
                                    label: "Explicit H"
                                    tip: "Add or remove explicit hydrogens"
                                    hasDropdown: true
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: explicitHMenu.popup(explicitHBtn, 0, explicitHBtn.height)
                                    Menu {
                                        id: explicitHMenu
                                        MenuItem { text: "Add Explicit H" + (root._hasChemSel ? " (selection)" : ""); onTriggered: root.win.executeStructureOp("unfoldH") }
                                        MenuItem { text: "Remove Explicit H" + (root._hasChemSel ? " (selection)" : ""); onTriggered: root.win.executeStructureOp("foldH") }
                                    }
                                }
                                RibbonButton {
                                    id: standardizeBtn
                                    iconSource: "icons/analyse.svg"
                                    label: "Standardize"
                                    tip: "Standardize, normalize, dearomatize, ionize, and R-groups"
                                    hasDropdown: true
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: standardizeMenu.popup(standardizeBtn, 0, standardizeBtn.height)
                                    Menu {
                                        id: standardizeMenu
                                        MenuItem { text: "Standardize" + (root._hasChemSel ? " (selection)" : ""); onTriggered: root.win.executeStructureOp("standardize") }
                                        MenuItem { text: "Normalize" + (root._hasChemSel ? " (selection)" : ""); onTriggered: root.win.executeStructureOp("normalize") }
                                        MenuItem { text: "Dearomatize" + (root._hasChemSel ? " (selection)" : ""); onTriggered: root.win.executeStructureOp("dearomatize") }
                                        MenuItem { text: "Ionize at pH…" + (root._hasChemSel ? " (selection)" : ""); onTriggered: root.win.ionizeDialog.open() }
                                        MenuSeparator {}
                                        MenuItem { text: "Layout Selected"; enabled: Selection.hasAtoms(root.win.activeSketch, 1); onTriggered: root.win.executeStructureOp("layoutSelected") }
                                        MenuItem { text: "R-Groups… (" + Theme.formatShortcut("Ctrl+R") + ")"; onTriggered: root.win.executeStructureOp("rgroups") }
                                    }
                                }
                                RibbonButton {
                                    id: tautomersBtn
                                    iconSource: "icons/tautomers.svg"
                                    label: "Tautomers"
                                    tip: "Enumerate tautomers or convert to canonical tautomer"
                                    hasDropdown: true
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: tautomersMenu.popup(tautomersBtn, 0, tautomersBtn.height)
                                    Menu {
                                        id: tautomersMenu
                                        MenuItem { text: "Enumerate Tautomers…" + (root._hasChemSel ? " (selection)" : ""); onTriggered: root.win.executeStructureOp("enumerate_tautomers") }
                                        MenuItem { text: "Canonical Tautomer" + (root._hasChemSel ? " (selection)" : ""); onTriggered: root.win.executeStructureOp("canonical_tautomer") }
                                    }
                                }
                            }

                            GroupDivider {}

                            RibbonGroup {
                                title: "Stereochemistry"
                                RibbonButton {
                                    iconSource: "icons/invert-stereo.svg"
                                    label: "Invert Stereo"
                                    tip: "Invert stereocenter(s) R/S or flip enantiomer"
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: root.win.executeStructureOp("invert_stereo")
                                }
                                RibbonButton {
                                    id: stereoGroupBtn
                                    iconSource: "icons/stereo-group.svg"
                                    label: "Stereo Group"
                                    tip: "Assign V3000 enhanced stereo group (ABS / AND / OR)"
                                    hasDropdown: true
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: stereoGroupMenu.popup(stereoGroupBtn, 0, stereoGroupBtn.height)
                                    Menu {
                                        id: stereoGroupMenu
                                        MenuItem { text: "Absolute (ABS)"; onTriggered: root.win.applyStereoGroup("abs", 0) }
                                        MenuSeparator {}
                                        MenuItem { text: "AND Enantiomer (&1)"; onTriggered: root.win.applyStereoGroup("and", 1) }
                                        MenuItem { text: "AND Enantiomer (&2)"; onTriggered: root.win.applyStereoGroup("and", 2) }
                                        MenuSeparator {}
                                        MenuItem { text: "OR Epimer (or1)"; onTriggered: root.win.applyStereoGroup("or", 1) }
                                        MenuItem { text: "OR Epimer (or2)"; onTriggered: root.win.applyStereoGroup("or", 2) }
                                    }
                                }
                                RibbonButton {
                                    iconSource: "icons/stereoisomers.svg"
                                    label: "Stereoisomers"
                                    tip: "Enumerate stereoisomers for unassigned centers and E/Z bonds" + (root._hasChemSel ? " (selection)" : "")
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: root.win.executeStructureOp("enumerate_stereoisomers")
                                }
                            }

                            GroupDivider {}

                            RibbonGroup {
                                title: "Naming & Check"
                                RibbonButton {
                                    iconSource: "icons/iupac-name.svg"
                                    label: "IUPAC Name"
                                    tip: root._hasChemSel ? "Place IUPAC name under selected structure(s)" : "Place IUPAC name under each structure"
                                    compact: root.collapsed
                                    enabled: !root._isBusy && !root._hasBatch
                                    onClicked: root.win.executeStructureOp("iupac_name")
                                }
                                RibbonButton {
                                    iconSource: "icons/name-to-structure.svg"
                                    label: "Name \u2192 Structure"
                                    tip: "Convert chemical name to 2D structure"
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: root.win.openNameToStructure()
                                }
                                RibbonButton {
                                    iconSource: "icons/check.svg"
                                    label: "Validate"
                                    tip: "Validate structure" + (root._hasChemSel ? " (selection)" : "")
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: root.win.executeStructureOp("check")
                                }
                                RibbonButton {
                                    iconSource: "icons/search.svg"
                                    label: "SMARTS"
                                    tip: "Search substructure (SMARTS)"
                                    compact: root.collapsed
                                    onClicked: root.win.executeStructureOp("smartsSearch")
                                }
                            }
                        }

                        // ── REACTION TAB ──────────────────────────────────────
                        RowLayout {
                            id: reactionRow
                            visible: root.activeTab === "Reaction"
                            height: ribbonFlick.height
                            spacing: 6

                            RibbonGroup {
                                title: "Arrows & Plus"
                                RibbonButton {
                                    id: arrowStyleBtn
                                    iconSource: "icons/reaction-arrow-open-angle.svg"
                                    label: "Arrow Style"
                                    tip: "Choose reaction arrow style"
                                    hasDropdown: true
                                    compact: root.collapsed
                                    activeState: !!(root.win.activeCanvas && root.win.activeCanvas.currentTool === "RXN_ARROW" && root.win.activeCanvas.currentArrowMode !== "curved-mechanism")
                                    onClicked: arrowStyleMenu.popup(arrowStyleBtn, 0, arrowStyleBtn.height)
                                    Menu {
                                        id: arrowStyleMenu
                                        MenuItem { text: "Filled Triangle"; onTriggered: if (root.win.activeCanvas) { root.win.activeCanvas.currentArrowMode = "filled-triangle"; root.win.selectTool("RXN_ARROW") } }
                                        MenuItem { text: "Open Angle"; onTriggered: if (root.win.activeCanvas) { root.win.activeCanvas.currentArrowMode = "open-angle"; root.win.selectTool("RXN_ARROW") } }
                                        MenuItem { text: "Retrosynthetic"; onTriggered: if (root.win.activeCanvas) { root.win.activeCanvas.currentArrowMode = "retrosynthetic"; root.win.selectTool("RXN_ARROW") } }
                                        MenuItem { text: "Equilibrium (\u2194)"; onTriggered: if (root.win.activeCanvas) { root.win.activeCanvas.currentArrowMode = "equilibrium-FF"; root.win.selectTool("RXN_ARROW") } }
                                        MenuItem { text: "Equilibrium (\u21CC)"; onTriggered: if (root.win.activeCanvas) { root.win.activeCanvas.currentArrowMode = "equilibrium-FH"; root.win.selectTool("RXN_ARROW") } }
                                    }
                                }
                                RibbonButton {
                                    iconSource: "icons/reaction-arrow-elliptical-arc-arrow-filled-triangle.svg"
                                    label: "Curved Arrow"
                                    tip: "Curved electron-pushing mechanism arrow"
                                    compact: root.collapsed
                                    activeState: !!(root.win.activeCanvas && root.win.activeCanvas.currentTool === "RXN_ARROW" && root.win.activeCanvas.currentArrowMode === "curved-mechanism")
                                    onClicked: {
                                        if (!root.win.activeCanvas) return
                                        if (root.win.activeCanvas.currentTool === "RXN_ARROW" && root.win.activeCanvas.currentArrowMode === "curved-mechanism") {
                                            root.win.selectTool("SELECT")
                                        } else {
                                            root.win.activeCanvas.currentArrowMode = "curved-mechanism"
                                            root.win.selectTool("RXN_ARROW")
                                        }
                                    }
                                }
                                RibbonButton {
                                    iconSource: "icons/reaction-arrow-multitail.svg"
                                    label: "Multi-tail"
                                    tip: "Multi-tail reaction arrow"
                                    compact: root.collapsed
                                    activeState: !!(root.win.activeCanvas && root.win.activeCanvas.currentTool === "MULTITAIL_ARROW")
                                    onClicked: root.win.selectTool("MULTITAIL_ARROW")
                                }
                                RibbonButton {
                                    iconSource: "icons/reaction-plus.svg"
                                    label: "Reaction +"
                                    tip: "Insert reaction plus sign"
                                    compact: root.collapsed
                                    activeState: !!(root.win.activeCanvas && root.win.activeCanvas.currentTool === "RXN_PLUS")
                                    onClicked: root.win.selectTool("RXN_PLUS")
                                }
                            }

                            GroupDivider {}

                            RibbonGroup {
                                title: "Atom Mapping"
                                RibbonButton {
                                    iconSource: "icons/reaction-map.svg"
                                    label: "Auto-map"
                                    tip: "Auto-map reaction atoms"
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: if (root.win.activeSketch && root.win.beginJob()) root.win.activeSketch.requestSerialize("automap")
                                }
                                RibbonButton {
                                    iconSource: "icons/clear.svg"
                                    label: "Clear Map"
                                    tip: "Clear reaction atom mapping"
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: if (root.win.activeSketch && root.win.beginJob()) root.win.activeSketch.requestSerialize("clear_mapping")
                                }
                                RibbonButton {
                                    iconSource: "icons/check.svg"
                                    label: "Reacting Centers"
                                    tip: "Correct reacting centers from mapping"
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: if (root.win.activeSketch && root.win.beginJob()) root.win.activeSketch.requestSerialize("correct_reacting_centers")
                                }
                            }

                            GroupDivider {}

                            RibbonGroup {
                                title: "Stoichiometry & Balance"
                                RibbonButton {
                                    iconSource: "icons/check-balance.svg"
                                    label: "Check Balance"
                                    tip: "Check reaction atom and charge balance"
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: root.win.checkReactionBalance()
                                }
                                RibbonButton {
                                    iconSource: "icons/stoichiometry-table.svg"
                                    label: "Stoichiometry Table"
                                    tip: "Toggle editable reaction stoichiometry calculator"
                                    compact: root.collapsed
                                    activeState: !!(root.win && root.win.stoichiometryPanelVisible)
                                    onClicked: root.win.stoichiometryPanelVisible = !root.win.stoichiometryPanelVisible
                                }
                            }

                            GroupDivider {}

                            RibbonGroup {
                                title: "Scheme"
                                RibbonButton {
                                    iconSource: "icons/file-thumbnail.svg"
                                    label: "Export Grid"
                                    tip: "Export reaction scheme grid"
                                    compact: root.collapsed
                                    onClicked: root.win.gridSaveDialog.open()
                                }
                            }
                        }

                        // ── ANALYSIS TAB ──────────────────────────────────────
                        RowLayout {
                            id: analysisRow
                            visible: root.activeTab === "Analysis"
                            height: ribbonFlick.height
                            spacing: 6

                            RibbonGroup {
                                title: "Mass Spectrometry"
                                RibbonButton {
                                    iconSource: "icons/analyse.svg"
                                    label: "Spectrum Viewer"
                                    tip: "Toggle Spectrum Viewer (" + Theme.formatShortcut("Ctrl+M") + ")"
                                    compact: root.collapsed
                                    activeState: !!(root.win && root.win.msPanelVisible)
                                    onClicked: root.win.msPanelVisible = !root.win.msPanelVisible
                                }
                                RibbonButton {
                                    iconSource: "icons/open.svg"
                                    label: "Import Spectrum"
                                    tip: "Import mzML / MGF / DTA / MSP"
                                    compact: root.collapsed
                                    enabled: !(root.win.activeSketch && root.win.activeSketch.ms && root.win.activeSketch.ms.busy)
                                    onClicked: root.win.fileDialogsGroup.msOpenDialog.open()
                                }
                                RibbonButton {
                                    iconSource: "icons/save.svg"
                                    label: "Export mzML"
                                    compact: root.collapsed
                                    enabled: !!(root.win.activeSketch && root.win.activeSketch.ms && root.win.activeSketch.ms.hasExperiment && !root.win.activeSketch.ms.busy)
                                    onClicked: root.win.fileDialogsGroup.msExportDialog.open()
                                }
                                RibbonButton {
                                    iconSource: "icons/clear.svg"
                                    label: "Clear Spectrum"
                                    compact: root.collapsed
                                    enabled: !!(root.win.activeSketch && root.win.activeSketch.ms && root.win.activeSketch.ms.hasExperiment && !root.win.activeSketch.ms.busy)
                                    onClicked: if (root.win.activeSketch && root.win.activeSketch.ms) root.win.activeSketch.ms.clearExperiment()
                                }
                            }

                            GroupDivider {}

                            RibbonGroup {
                                title: "Comparison & Bio"
                                RibbonButton {
                                    iconSource: "icons/search.svg"
                                    label: "Compare Similarity"
                                    compact: root.collapsed
                                    onClicked: root.win.similarityDialog.open()
                                }
                                RibbonButton {
                                    iconSource: "icons/biopolymer.svg"
                                    label: "Biopolymer"
                                    compact: root.collapsed
                                    onClicked: root.win.biopolymerDialog.open()
                                }
                            }

                            GroupDivider {}

                            RibbonGroup {
                                title: "Settings"
                                RibbonButton {
                                    iconSource: "icons/layout.svg"
                                    label: "Drawing Settings"
                                    compact: root.collapsed
                                    onClicked: root.win.settingsDialogsGroup.settingsDialog.open()
                                }
                            }
                        }

                        // ── VIEW TAB ──────────────────────────────────────────
                        RowLayout {
                            id: viewRow
                            visible: root.activeTab === "View"
                            height: ribbonFlick.height
                            spacing: 6

                            RibbonGroup {
                                title: "Zoom"
                                RibbonButton {
                                    iconSource: "icons/fit.svg"
                                    label: "Fit to Screen"
                                    tip: "Fit to screen (" + Theme.formatShortcut("Ctrl+0") + ")"
                                    compact: root.collapsed
                                    enabled: !!(root.win && root.win.activeCanvas)
                                    onClicked: if (root.win.activeCanvas) root.win.activeCanvas.fitToMolecule()
                                }
                                RibbonButton {
                                    iconSource: "icons/zoom-in.svg"
                                    label: "Zoom In"
                                    compact: root.collapsed
                                    onClicked: root.win.zoomLevel = Math.min(3.0, root.win.zoomLevel + 0.1)
                                }
                                RibbonButton {
                                    iconSource: "icons/zoom-out.svg"
                                    label: "Zoom Out"
                                    compact: root.collapsed
                                    onClicked: root.win.zoomLevel = Math.max(0.1, root.win.zoomLevel - 0.1)
                                }
                                RibbonButton {
                                    iconSource: "icons/fit.svg"
                                    label: "Reset 100%"
                                    compact: root.collapsed
                                    onClicked: root.win.zoomLevel = 1.0
                                }
                            }

                            GroupDivider {}

                            RibbonGroup {
                                title: "Display"
                                RibbonButton {
                                    iconSource: "icons/arom.svg"
                                    label: "CPK Colors"
                                    compact: root.collapsed
                                    activeState: Theme.cpkColorsEnabled
                                    onClicked: {
                                        root.win.uiSettings.cpkColorsEnabled = !root.win.uiSettings.cpkColorsEnabled
                                        Theme.cpkColorsEnabled = root.win.uiSettings.cpkColorsEnabled
                                    }
                                }
                                RibbonButton {
                                    iconSource: "icons/explicit-hydrogens.svg"
                                    label: "Show Hydrogens"
                                    compact: root.collapsed
                                    activeState: !!(root.win.activeCanvas && root.win.activeCanvas.showExplicitH)
                                    onClicked: if (root.win.activeCanvas) root.win.activeCanvas.showExplicitH = !root.win.activeCanvas.showExplicitH
                                }
                                RibbonButton {
                                    iconSource: "icons/stoichiometry-table.svg"
                                    label: "Properties Pane"
                                    compact: root.collapsed
                                    activeState: !!(root.win.uiSettings && root.win.uiSettings.panelState === "docked")
                                    onClicked: root.win.uiSettings.panelState = (root.win.uiSettings.panelState === "docked" ? "collapsed" : "docked")
                                }
                                RibbonButton {
                                    iconSource: "icons/layout.svg"
                                    label: "Single-Line Ribbon"
                                    compact: root.collapsed
                                    activeState: root.collapsed
                                    onClicked: root.toggleCollapsed()
                                }
                            }
                        }
                    }

                    // Overflow menu button — shown only when active tab overflows horizontally
                    T.AbstractButton {
                        id: overflowBtn
                        visible: ribbonFlick.contentWidth > ribbonFlick.width + 2
                        Layout.alignment: root.collapsed ? Qt.AlignVCenter : Qt.AlignBottom
                        Layout.bottomMargin: root.collapsed ? 0 : 2
                        implicitWidth: 24
                        implicitHeight: 24
                        hoverEnabled: true
                        focusPolicy: Qt.TabFocus
                        Accessible.role: Accessible.ButtonMenu
                        Accessible.name: "More commands"
                        Accessible.onPressAction: if (enabled) clicked()
                        Keys.onReturnPressed: if (enabled) clicked()
                        Keys.onEnterPressed: if (enabled) clicked()
                        ToolTip.text: "More commands (scroll ribbon or pick here)"
                        ToolTip.visible: hovered
                        ToolTip.delay: 500
                        onClicked: overflowMenu.popup(overflowBtn, -160, overflowBtn.height)
                        background: Rectangle {
                            radius: Theme.radiusControl
                            color: overflowBtn.hovered ? Theme.hover : "transparent"
                        }
                        FocusRing {
                            anchors.fill: parent
                            visible: overflowBtn.activeFocus
                            radius: Theme.radiusControl
                        }
                        contentItem: Text {
                            text: "\u22EF"
                            color: Theme.textSecondary
                            font { pixelSize: 13; family: Theme.fontFamily }
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        Menu {
                            id: overflowMenu
                            MenuItem { text: "Scroll Left"; enabled: ribbonFlick.contentX > 0; onTriggered: ribbonFlick.contentX = Math.max(0, ribbonFlick.contentX - 240) }
                            MenuItem { text: "Scroll Right"; enabled: ribbonFlick.contentX < ribbonFlick.contentWidth - ribbonFlick.width; onTriggered: ribbonFlick.contentX = Math.min(ribbonFlick.contentWidth - ribbonFlick.width, ribbonFlick.contentX + 240) }
                            MenuSeparator {}
                            MenuItem { text: root.collapsed ? "Expand Classic Ribbon" : "Collapse to Single-Line Ribbon"; onTriggered: root.toggleCollapsed() }
                        }
                    }

                    // Collapse / expand chevron anchored at bottom-right (expanded) or right (single-line)
                    T.AbstractButton {
                        id: collapseBtn
                        Layout.alignment: root.collapsed ? Qt.AlignVCenter : Qt.AlignBottom
                        Layout.bottomMargin: root.collapsed ? 0 : 2
                        implicitWidth: 24
                        implicitHeight: 24
                        hoverEnabled: true
                        focusPolicy: Qt.TabFocus
                        Accessible.role: Accessible.Button
                        Accessible.name: root.collapsed ? "Expand Ribbon" : "Collapse to Single-Line Ribbon"
                        Accessible.onPressAction: if (enabled) clicked()
                        Keys.onReturnPressed: if (enabled) clicked()
                        Keys.onEnterPressed: if (enabled) clicked()
                        ToolTip.text: root.collapsed ? "Expand Classic Ribbon" : "Switch to Single-Line Ribbon"
                        ToolTip.visible: hovered
                        ToolTip.delay: 500
                        onClicked: root.toggleCollapsed()

                        background: Rectangle {
                            radius: Theme.radiusControl
                            color: collapseBtn.down ? Theme.pressed : (collapseBtn.hovered ? Theme.hover : "transparent")
                        }
                        FocusRing {
                            anchors.fill: parent
                            visible: collapseBtn.activeFocus
                            radius: Theme.radiusControl
                        }
                        contentItem: Text {
                            text: root.collapsed ? "\u2304" : "\u2303"
                            color: Theme.textSecondary
                            font { pixelSize: 13; family: Theme.fontFamily }
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }
        }
    }
}
