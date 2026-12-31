import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Templates as T
import Sketch.App
import "js/Selection.js" as Selection
import "js/PageSizes.js" as PageSizes
import "js/RecentFiles.js" as RecentFiles
import "js/TextFormatting.js" as TextFormatting
import "components"

Rectangle {
    id: root
    required property var win

    function _sc(actionId) {
        return ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor(actionId) : ""
    }
    function _scTip(label, actionId) {
        return Theme.formatShortcutTip(label, root._sc(actionId))
    }
    property string ribbonMode: "classic" // "classic" | "simplified" | "minimized"
    property bool flyoutOpen: false
    property string activeTab: "Home"

    readonly property bool isMinimized: ribbonMode === "minimized"
    readonly property bool collapsed: ribbonMode === "simplified"
    readonly property bool _reduce1: root.width > 0 && root.width < 1120
    readonly property bool _reduce2: root.width > 0 && root.width < 940
    readonly property real _cardHeight: (root.collapsed ? Theme.ribbonSingleLineHeight : Theme.ribbonExpandedHeight) + 4

    signal ribbonModeSelected(string mode)
    signal toggleCollapsed()

    Layout.fillWidth: true
    implicitHeight: tabStrip.height + (root.isMinimized ? 0 : root._cardHeight)
    Layout.preferredHeight: implicitHeight
    color: Theme.background
    z: 100

    readonly property var _tabs: ["Home", "Structure", "Reaction", "Analysis", "View"]
    readonly property bool _hasChemSel: Selection.hasChemistry(root.win ? root.win.activeSketch : null)
    readonly property bool _isBusy: !!(root.win && (root.win.isProcessing || root.win._annotationBatch !== null))
    readonly property bool _hasBatch: !!(root.win && root.win._annotationBatch !== null)
    readonly property var _activeCanvas: root.win ? root.win.activeCanvas : null
    readonly property var _activeSketch: root.win ? root.win.activeSketch : null
    readonly property bool _textEditing: !!(_activeCanvas && _activeCanvas.isEditingText)
    readonly property var _selTextPrim: (_activeCanvas && !_textEditing && _activeCanvas.selectedTextId >= 0)
        ? _activeCanvas.findTextPrim(_activeCanvas.selectedTextId)
        : null
    readonly property bool _hasTextTarget: _textEditing || _selTextPrim !== null
    readonly property string _docFontFamily: (_activeSketch && _activeSketch.docFontFamily) ? _activeSketch.docFontFamily : Theme.fontFamily
    readonly property real _docFontSize: (_activeSketch && _activeSketch.docFontSize > 0) ? _activeSketch.docFontSize : 10
    readonly property string _curFontFamily: _textEditing
        ? _activeCanvas.inlineEditorFontFamily
        : TextFormatting.effectiveFontFamily(_selTextPrim, _docFontFamily, Theme.fontFamily)
    readonly property real _curFontSize: _textEditing
        ? _activeCanvas.inlineEditorFontSizePt
        : TextFormatting.effectiveFontSizePt(_selTextPrim, _docFontSize)
    readonly property bool _curBold: _textEditing ? _activeCanvas.inlineEditorBold : !!(_selTextPrim && _selTextPrim.bold)
    readonly property bool _curItalic: _textEditing ? _activeCanvas.inlineEditorItalic : !!(_selTextPrim && _selTextPrim.italic)
    readonly property bool _curUnderline: _textEditing ? _activeCanvas.inlineEditorUnderline : !!(_selTextPrim && _selTextPrim.underline)
    readonly property string _curColor: _textEditing ? _activeCanvas.inlineEditorColor : ((_selTextPrim && _selTextPrim.color) ? _selTextPrim.color : "")
    readonly property string _curAlign: _textEditing ? _activeCanvas.inlineEditorAlign : ((_selTextPrim && _selTextPrim.align) ? _selTextPrim.align : "left")
    readonly property var _fontFamilies: TextFormatting.curatedFontList(SettingsService.getAvailableFonts())
    readonly property var _fontSizePresets: TextFormatting.fontSizePresets()

    onActiveTabChanged: {
        ribbonFlick.contentX = 0
    }
    onRibbonModeChanged: {
        flyoutOpen = false
    }

    function _afterCommand() {
        if (root.isMinimized) root.flyoutOpen = false
    }

    function _setMode(mode) {
        flyoutOpen = false
        root.ribbonModeSelected(mode)
        if (mode === "simplified" || mode === "classic") root.toggleCollapsed()
    }

    function _stepFontSize(delta) {
        const next = Math.max(6, Math.min(72, Math.round(root._curFontSize) + delta))
        if (root._hasTextTarget && root._activeCanvas) {
            root._activeCanvas.applyTextStylePatch({ fontSize: next })
        } else if (root._activeSketch) {
            root._activeSketch.setDefaultFontStyle(root._docFontFamily, next)
        }
    }

    component GroupDivider: Rectangle {
        Layout.preferredWidth: 1
        Layout.fillHeight: true
        Layout.topMargin: root.collapsed ? 6 : 5
        Layout.bottomMargin: root.collapsed ? 6 : 5
        Layout.leftMargin: 2
        Layout.rightMargin: 2
        color: Theme.outline
    }

    component RibbonGroup: ColumnLayout {
        id: grp
        property string title: ""
        default property alias body: grpRow.data
        Layout.fillHeight: true
        spacing: 1

        RowLayout {
            id: grpRow
            Layout.fillHeight: true
            Layout.alignment: Qt.AlignVCenter | Qt.AlignHCenter
            spacing: 1
        }

        Text {
            visible: !root.collapsed && grp.title !== ""
            Layout.alignment: Qt.AlignHCenter
            Layout.bottomMargin: 0
            textFormat: Text.PlainText
            text: grp.title
            color: Theme.textSecondary
            font { pixelSize: 10; family: Theme.fontFamily }
        }
    }

    Menu {
        id: ribbonModeMenu
        MenuItem {
            text: (root.ribbonMode === "classic" ? "\u2713 " : "   ") + "Classic Ribbon"
            onTriggered: root._setMode("classic")
        }
        MenuItem {
            text: (root.ribbonMode === "simplified" ? "\u2713 " : "   ") + "Single-Line Ribbon"
            onTriggered: root._setMode("simplified")
        }
        MenuItem {
            text: (root.ribbonMode === "minimized" ? "\u2713 " : "   ") + "Show Tabs Only"
            onTriggered: root._setMode("minimized")
        }
    }

    // ── Top Ribbon Tab Strip ──────────────────────────────────────────────
    Item {
        id: tabStrip
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
        }
        height: 28

        RowLayout {
            anchors {
                fill: parent
                leftMargin: 6
                rightMargin: 8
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
                    tip: root._scTip("Save", "app.save")
                    cellWidth: 24
                    cellHeight: 24
                    iconSize: 14
                    enabled: !!(root.win && root.win.activeSketch)
                    onClicked: root.win.saveActive(false)
                }
                IconCell {
                    iconSource: "icons/undo.svg"
                    tip: root._scTip("Undo", "app.undo")
                    cellWidth: 24
                    cellHeight: 24
                    iconSize: 14
                    enabled: !!(root.win && root.win.activeCanvas && root.win.activeCanvas.canUndo)
                    onClicked: if (root.win.activeCanvas) root.win.activeCanvas.undo()
                }
                IconCell {
                    iconSource: "icons/redo.svg"
                    tip: root._scTip("Redo", "app.redo")
                    cellWidth: 24
                    cellHeight: 24
                    iconSize: 14
                    enabled: !!(root.win && root.win.activeCanvas && root.win.activeCanvas.canRedo)
                    onClicked: if (root.win.activeCanvas) root.win.activeCanvas.redo()
                }
            }

            // File backstage dropdown trigger
            T.AbstractButton {
                id: fileTabBtn
                implicitWidth: fileTabText.implicitWidth + 22
                implicitHeight: 26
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
                        if (root.win && root.win.activeCanvas) {
                            root.win.activeCanvas.forceActiveFocus()
                        }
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
                        MenuItemRow { text: "New Document"; shortcutHint: root._sc("app.new_doc"); onTriggered: root.win.addDocumentFlushed() }
                        MenuItemRow { text: "Open…"; iconSource: "open.svg"; shortcutHint: root._sc("app.open"); onTriggered: root.win.openDialog.open() }
                        MenuItemRow { text: "Save"; iconSource: "save.svg"; shortcutHint: root._sc("app.save"); onTriggered: root.win.saveActive(false) }
                        MenuItemRow { text: "Save As…"; iconSource: "save.svg"; shortcutHint: root._sc("app.save_as"); onTriggered: root.win.saveActive(true) }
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
                        MenuItemRow { text: "Load from SMILES…"; iconSource: "smiles_in.svg"; shortcutHint: root._sc("app.load_smiles"); onTriggered: root.win.smilesDialog.open() }
                        MenuItemRow { text: "Load from InChI…"; iconSource: "smiles_in.svg"; onTriggered: root.win.inchiLoadDialog.open() }
                        MenuItemRow { text: "Name / Formula \u2192 Structure…"; iconSource: "name-to-structure.svg"; onTriggered: root.win.openNameToStructure() }
                        MenuItemRow { text: "Biopolymer Workspace"; iconSource: "biopolymer.svg"; shortcutHint: root._sc("app.biopolymer"); onTriggered: root.win.openBiopolymerWorkspace("import") }
                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
                        MenuItemRow { text: "Export as PDF…"; iconSource: "file-thumbnail.svg"; onTriggered: root.win.printToPdf() }
                        MenuItemRow { text: "Export Reaction Scheme (Grid)…"; iconSource: "file-thumbnail.svg"; onTriggered: root.win.gridSaveDialog.open() }
                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
                        MenuItemRow { text: "Keyboard Shortcuts"; onTriggered: root.win.taskDialogsGroup.shortcutsDialog.open() }
                        MenuItemRow { text: "Options\u2026"; shortcutHint: root._sc("app.options"); onTriggered: root.win.openAppOptions(0) }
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
                    readonly property bool isActive: root.activeTab === modelData && (!root.isMinimized || root.flyoutOpen)
                    implicitWidth: tabLabel.implicitWidth + 20
                    implicitHeight: 26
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

                    onClicked: {
                        if (root.isMinimized) {
                            if (root.activeTab === modelData) root.flyoutOpen = !root.flyoutOpen
                            else { root.activeTab = modelData; root.flyoutOpen = true }
                        } else {
                            root.activeTab = modelData
                        }
                    }
                    onDoubleClicked: {
                        root.flyoutOpen = false
                        root.ribbonModeSelected(root.isMinimized ? "classic" : "minimized")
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
                                bold: root.activeTab === tabBtn.modelData && (!root.isMinimized || root.flyoutOpen)
                                family: Theme.fontFamily
                            }
                        }
                        Rectangle {
                            visible: root.activeTab === tabBtn.modelData && (!root.isMinimized || root.flyoutOpen)
                            width: Math.max(18, tabLabel.implicitWidth)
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

            // Application Options gear button (accessible on all platforms)
            T.AbstractButton {
                id: tabStripOptionsBtn
                visible: !Theme.isWindows
                Layout.alignment: Qt.AlignVCenter
                implicitWidth: 24
                implicitHeight: 22
                hoverEnabled: true
                focusPolicy: Qt.TabFocus
                Accessible.role: Accessible.Button
                Accessible.name: "Application Options"
                Accessible.onPressAction: if (enabled) clicked()
                Keys.onReturnPressed: if (enabled) clicked()
                Keys.onEnterPressed: if (enabled) clicked()
                ToolTip.text: root._scTip("Options", "app.options")
                ToolTip.visible: hovered
                ToolTip.delay: 500
                onClicked: root.win.openAppOptions(0)
                background: Rectangle {
                    radius: Theme.radiusControl
                    color: tabStripOptionsBtn.hovered ? Theme.hover : "transparent"
                }
                FocusRing {
                    anchors.fill: parent
                    visible: tabStripOptionsBtn.activeFocus
                    radius: Theme.radiusControl
                }
                contentItem: Text {
                    text: Theme.icon(0xE713, 0xF0493)
                    color: Theme.textSecondary
                    font { family: Theme.fontIcons; pixelSize: 13 }
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }

            // Visible in Show Tabs Only mode so user can always restore or switch ribbon layout
            T.AbstractButton {
                id: tabStripExpandBtn
                visible: root.isMinimized
                Layout.alignment: Qt.AlignVCenter
                implicitWidth: 24
                implicitHeight: 22
                hoverEnabled: true
                focusPolicy: Qt.TabFocus
                Accessible.role: Accessible.ButtonMenu
                Accessible.name: "Ribbon display options"
                Accessible.onPressAction: if (enabled) clicked()
                Keys.onReturnPressed: if (enabled) clicked()
                Keys.onEnterPressed: if (enabled) clicked()
                ToolTip.text: "Ribbon display options"
                ToolTip.visible: hovered
                ToolTip.delay: 500
                onClicked: ribbonModeMenu.popup(tabStripExpandBtn, -120, tabStripExpandBtn.height)
                background: Rectangle {
                    radius: Theme.radiusControl
                    color: tabStripExpandBtn.hovered ? Theme.hover : "transparent"
                }
                FocusRing {
                    anchors.fill: parent
                    visible: tabStripExpandBtn.activeFocus
                    radius: Theme.radiusControl
                }
                contentItem: Text {
                    text: Theme.icon(0xE70D, 0xF0140)
                    color: Theme.textSecondary
                    font { pixelSize: 10; family: Theme.fontIcons }
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }

    // ── Floating Rounded Ribbon Card (anchored below tabStrip; overlays workspace when minimized flyout is open) ──
    Item {
        id: cardWrapper
        anchors {
            top: tabStrip.bottom
            left: parent.left
            right: parent.right
        }
        height: root._cardHeight
        visible: !root.isMinimized || root.flyoutOpen
        z: root.isMinimized ? 200 : 1

        // Soft bottom elevation strip (Office floating card feel)
        Rectangle {
            anchors {
                fill: ribbonCard
                topMargin: root.isMinimized ? 4 : 2
                bottomMargin: root.isMinimized ? -4 : -2
            }
            radius: Theme.radiusSurface
            color: root.isMinimized ? "#24000000" : Theme.cardShadow
        }

        Rectangle {
            id: ribbonCard
            anchors {
                top: parent.top
                left: parent.left
                right: parent.right
                leftMargin: 6
                rightMargin: 6
                bottom: parent.bottom
                bottomMargin: 4
            }
            radius: Theme.radiusSurface
            color: Theme.surface
            border.color: Theme.outline
            border.width: 1

            // Consume clicks/presses on unused ribbon card background so minimized flyout never leaks to the canvas
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.AllButtons
                preventStealing: true
            }

            RowLayout {
                anchors {
                    fill: parent
                    leftMargin: 6
                    rightMargin: 4
                    topMargin: 2
                    bottomMargin: 2
                }
                spacing: 3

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

                    WheelHandler {
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                        enabled: ribbonFlick.contentWidth > ribbonFlick.width
                        onWheel: function(event) {
                            const delta = event.angleDelta.x !== 0 ? event.angleDelta.x : event.angleDelta.y
                            ribbonFlick.contentX = Math.max(0, Math.min(ribbonFlick.contentWidth - ribbonFlick.width, ribbonFlick.contentX - delta))
                        }
                    }

                    // ── HOME TAB: Clipboard | Font | Arrange | Document ──
                    RowLayout {
                        id: homeRow
                        visible: root.activeTab === "Home"
                        height: ribbonFlick.height
                        spacing: 3

                        RibbonGroup {
                            title: "Clipboard"
                            RibbonButton {
                                iconSource: "icons/paste.svg"
                                label: "Paste"
                                tip: root._scTip("Paste", "app.paste")
                                compact: root.collapsed
                                enabled: !!(root.win && root.win.activeCanvas)
                                onClicked: {
                                    if (root.win.activeCanvas) root.win.activeCanvas.pasteSelection()
                                    root._afterCommand()
                                }
                            }
                            GridLayout {
                                columns: root.collapsed ? 3 : 1
                                columnSpacing: 2
                                rowSpacing: 0
                                Layout.alignment: Qt.AlignVCenter
                                RibbonButton {
                                    iconSource: "icons/cut.svg"
                                    label: "Cut"
                                    tip: root._scTip("Cut", "app.cut")
                                    compact: root.collapsed
                                    horizontalInExpanded: true
                                    enabled: !!(root.win && root.win.activeCanvas)
                                    onClicked: {
                                        if (root.win.activeCanvas) root.win.activeCanvas.cutSelection()
                                        root._afterCommand()
                                    }
                                }
                                RibbonButton {
                                    iconSource: "icons/copy.svg"
                                    label: "Copy"
                                    tip: root._scTip("Copy", "app.copy")
                                    compact: root.collapsed
                                    horizontalInExpanded: true
                                    enabled: !!(root.win && root.win.activeCanvas)
                                    onClicked: {
                                        if (root.win.activeCanvas) root.win.activeCanvas.copySelection()
                                        root._afterCommand()
                                    }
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
                                        MenuItem { text: root._scTip("Copy as Image", "app.copy_image"); onTriggered: { if (root.win.activeCanvas) root.win.activeCanvas.copyAsImage(); root._afterCommand() } }
                                        MenuSeparator {}
                                        MenuItem { text: "Copy SMILES" + (root._hasChemSel ? " (selection)" : ""); onTriggered: { if (root.win.activeSketch) root.win.activeSketch.requestSerialize("smiles"); root._afterCommand() } }
                                        MenuItem { text: "Copy Canonical SMILES" + (root._hasChemSel ? " (selection)" : ""); onTriggered: { if (root.win.activeSketch) root.win.activeSketch.requestSerialize("canonical_smiles"); root._afterCommand() } }
                                        MenuItem { text: "Copy InChI" + (root._hasChemSel ? " (selection)" : ""); onTriggered: { if (root.win.activeSketch) root.win.activeSketch.requestSerialize("inchi"); root._afterCommand() } }
                                        MenuItem { text: "Copy InChIKey" + (root._hasChemSel ? " (selection)" : ""); onTriggered: { if (root.win.activeSketch) root.win.activeSketch.requestSerialize("inchikey"); root._afterCommand() } }
                                        MenuItem { text: "Copy Hash" + (root._hasChemSel ? " (selection)" : ""); onTriggered: { if (root.win.activeSketch) root.win.activeSketch.requestSerialize("hash"); root._afterCommand() } }
                                        MenuItem { text: "Copy Mass Composition" + (root._hasChemSel ? " (selection)" : ""); onTriggered: { if (root.win.activeSketch) root.win.activeSketch.requestSerialize("mass_composition"); root._afterCommand() } }
                                        MenuItem { text: "Copy pKa Values" + (root._hasChemSel ? " (selection)" : ""); onTriggered: { if (root.win.activeSketch) root.win.activeSketch.requestSerialize("pka_values"); root._afterCommand() } }
                                        MenuItem { text: "Copy as MOL" + (root._hasChemSel ? " (selection)" : ""); onTriggered: { if (root.win.activeSketch) root.win.activeSketch.requestSerialize("copy_mol"); root._afterCommand() } }
                                        MenuSeparator {}
                                        MenuItem { text: "Save Selection as Template…"; enabled: Selection.hasAtoms(root.win.activeSketch, 1); onTriggered: { root.win.saveSelectionAsTemplate(); root._afterCommand() } }
                                    }
                                }
                            }
                        }

                        GroupDivider {}

                        RibbonGroup {
                            title: "Font"
                            component MiniFmtBtn: T.AbstractButton {
                                id: mfBtn
                                property string glyph: ""
                                property bool isIconGlyph: false
                                property bool activeState: false
                                property bool boldGlyph: false
                                property bool italicGlyph: false
                                property bool underlineGlyph: false
                                property string tip: ""
                                implicitWidth: (!isIconGlyph && glyph.length > 1 && glyph !== "X\u2082" && glyph !== "X\u00B2") ? 24 : 22
                                implicitHeight: 21
                                hoverEnabled: true
                                focusPolicy: Qt.TabFocus
                                Accessible.name: tip !== "" ? tip : glyph
                                ToolTip.visible: hovered && tip !== ""
                                ToolTip.text: tip
                                background: Rectangle {
                                    radius: 3
                                    color: mfBtn.activeState ? Theme.accentLight : (mfBtn.hovered && mfBtn.enabled ? Theme.hover : "transparent")
                                    border.color: mfBtn.activeState ? Theme.accent : "transparent"
                                    border.width: mfBtn.activeState ? 1 : 0
                                }
                                contentItem: Text {
                                    text: mfBtn.glyph
                                    color: !mfBtn.enabled ? Theme.textTertiary : (mfBtn.activeState ? Theme.accent : Theme.textPrimary)
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    font {
                                        family: mfBtn.isIconGlyph ? Theme.fontIcons : Theme.fontFamily
                                        pixelSize: mfBtn.isIconGlyph ? 13 : 11
                                        bold: !mfBtn.isIconGlyph && mfBtn.boldGlyph
                                        italic: !mfBtn.isIconGlyph && mfBtn.italicGlyph
                                        underline: !mfBtn.isIconGlyph && mfBtn.underlineGlyph
                                    }
                                }
                                FocusRing {
                                    anchors.fill: parent
                                    visible: mfBtn.activeFocus
                                    radius: 3
                                }
                            }

                            GridLayout {
                                columns: root.collapsed ? 2 : 1
                                columnSpacing: 4
                                rowSpacing: 2
                                Layout.alignment: Qt.AlignVCenter

                                RowLayout {
                                    spacing: 2
                                    ComboBox {
                                        id: ribbonFontFamilyCombo
                                        Layout.preferredWidth: root.collapsed ? 100 : 112
                                        implicitHeight: 21
                                        font { pixelSize: 11; family: Theme.fontFamily }
                                        focusPolicy: Qt.TabFocus
                                        model: root._fontFamilies
                                        displayText: root._curFontFamily
                                        enabled: !!root._activeSketch && !root._isBusy
                                        Accessible.name: "Font family"
                                        ToolTip.visible: hovered
                                        ToolTip.text: root._hasTextTarget ? "Selected text font family" : "Default document font family"
                                        onActivated: {
                                            if (root._hasTextTarget && root._activeCanvas) {
                                                root._activeCanvas.applyTextStylePatch({ fontFamily: currentText })
                                            } else if (root._activeSketch) {
                                                root._activeSketch.setDefaultFontStyle(currentText, root._docFontSize)
                                            }
                                        }
                                        Binding on currentIndex {
                                            value: ribbonFontFamilyCombo.find(root._curFontFamily)
                                            restoreMode: Binding.RestoreNone
                                        }
                                    }
                                    ComboBox {
                                        id: ribbonFontSizeCombo
                                        Layout.preferredWidth: root.collapsed ? 68 : 72
                                        implicitHeight: 21
                                        font { pixelSize: 11; family: Theme.fontFamily }
                                        focusPolicy: Qt.TabFocus
                                        model: root._fontSizePresets
                                        displayText: TextFormatting.formatFontSizePt(root._curFontSize) + " pt"
                                        enabled: !!root._activeSketch && !root._isBusy
                                        Accessible.name: "Font size"
                                        ToolTip.visible: hovered
                                        ToolTip.text: root._hasTextTarget ? "Selected text font size" : "Default document font size"
                                        onActivated: {
                                            const sz = Number(currentText)
                                            if (isNaN(sz) || sz <= 0) return
                                            if (root._hasTextTarget && root._activeCanvas) {
                                                root._activeCanvas.applyTextStylePatch({ fontSize: sz })
                                            } else if (root._activeSketch) {
                                                root._activeSketch.setDefaultFontStyle(root._docFontFamily, sz)
                                            }
                                        }
                                        Binding on currentIndex {
                                            value: Math.max(0, root._fontSizePresets.indexOf(Math.round(root._curFontSize)))
                                            restoreMode: Binding.RestoreNone
                                        }
                                    }
                                    MiniFmtBtn {
                                        glyph: "A+"
                                        tip: "Increase font size"
                                        enabled: !!root._activeSketch && !root._isBusy
                                        onClicked: root._stepFontSize(1)
                                    }
                                    MiniFmtBtn {
                                        glyph: "A\u2212"
                                        tip: "Decrease font size"
                                        enabled: !!root._activeSketch && !root._isBusy
                                        onClicked: root._stepFontSize(-1)
                                    }
                                }

                                RowLayout {
                                    spacing: 1
                                    MiniFmtBtn {
                                        glyph: "B"
                                        boldGlyph: true
                                        tip: "Bold (Ctrl+B)"
                                        enabled: root._hasTextTarget
                                        activeState: root._hasTextTarget && root._curBold
                                        onClicked: if (root._activeCanvas) root._activeCanvas.toggleSelectedOrEditingStyle("bold")
                                    }
                                    MiniFmtBtn {
                                        glyph: "I"
                                        italicGlyph: true
                                        tip: "Italic (Ctrl+I)"
                                        enabled: root._hasTextTarget
                                        activeState: root._hasTextTarget && root._curItalic
                                        onClicked: if (root._activeCanvas) root._activeCanvas.toggleSelectedOrEditingStyle("italic")
                                    }
                                    MiniFmtBtn {
                                        glyph: "U"
                                        underlineGlyph: true
                                        tip: "Underline (Ctrl+U)"
                                        enabled: root._hasTextTarget
                                        activeState: root._hasTextTarget && root._curUnderline
                                        onClicked: if (root._activeCanvas) root._activeCanvas.toggleSelectedOrEditingStyle("underline")
                                    }
                                    MiniFmtBtn {
                                        glyph: "X\u2082"
                                        tip: "Subscript / toggle formula subscripts"
                                        enabled: root._hasTextTarget
                                        onClicked: if (root._activeCanvas) root._activeCanvas.applySelectedOrEditingSubscript()
                                    }
                                    MiniFmtBtn {
                                        glyph: "X\u00B2"
                                        tip: "Superscript selection"
                                        enabled: root._hasTextTarget
                                        onClicked: if (root._activeCanvas) root._activeCanvas.applySelectedOrEditingSuperscript()
                                    }
                                    MiniFmtBtn {
                                        id: ribbonSymBtn
                                        glyph: "\u03A9"
                                        tip: "Insert chemical symbol"
                                        enabled: root._hasTextTarget
                                        onClicked: ribbonSymbolPopup.opened ? ribbonSymbolPopup.close() : ribbonSymbolPopup.open()

                                        Popup {
                                            id: ribbonSymbolPopup
                                            y: ribbonSymBtn.height + 4
                                            x: -60
                                            padding: 6
                                            focus: true
                                            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                                            onOpened: {
                                                const first = ribbonSymRepeater.itemAt(0)
                                                if (first) first.forceActiveFocus()
                                            }
                                            background: Rectangle {
                                                color: Theme.surface
                                                border.color: Theme.outline
                                                border.width: 1
                                                radius: 6
                                            }
                                            contentItem: Grid {
                                                columns: 5
                                                spacing: 3
                                                Repeater {
                                                    id: ribbonSymRepeater
                                                    model: TextFormatting.chemSymbols()
                                                    delegate: T.AbstractButton {
                                                        id: rsymBtn
                                                        required property string modelData
                                                        implicitWidth: 26
                                                        implicitHeight: 24
                                                        hoverEnabled: true
                                                        focusPolicy: Qt.StrongFocus
                                                        Accessible.name: "Insert " + modelData
                                                        background: Rectangle {
                                                            radius: 3
                                                            color: (rsymBtn.hovered || rsymBtn.activeFocus) ? Theme.hover : "transparent"
                                                            border.color: rsymBtn.activeFocus ? Theme.accent : "transparent"
                                                            border.width: rsymBtn.activeFocus ? 1 : 0
                                                        }
                                                        contentItem: Text {
                                                            text: rsymBtn.modelData
                                                            color: Theme.textPrimary
                                                            font { family: Theme.fontFamily; pixelSize: 12 }
                                                            horizontalAlignment: Text.AlignHCenter
                                                            verticalAlignment: Text.AlignVCenter
                                                        }
                                                        onClicked: {
                                                            ribbonSymbolPopup.close()
                                                            if (root._activeCanvas) root._activeCanvas.insertSelectedOrEditingSymbol(modelData)
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                    MiniFmtBtn {
                                        glyph: Theme.icon(0xE8E4, 0xF0262)
                                        isIconGlyph: true
                                        tip: "Align left"
                                        enabled: root._hasTextTarget
                                        activeState: root._hasTextTarget && root._curAlign === "left"
                                        onClicked: if (root._activeCanvas) root._activeCanvas.applyTextStylePatch({ align: "left" })
                                    }
                                    MiniFmtBtn {
                                        glyph: Theme.icon(0xE8E3, 0xF0260)
                                        isIconGlyph: true
                                        tip: "Align center"
                                        enabled: root._hasTextTarget
                                        activeState: root._hasTextTarget && root._curAlign === "center"
                                        onClicked: if (root._activeCanvas) root._activeCanvas.applyTextStylePatch({ align: "center" })
                                    }
                                    MiniFmtBtn {
                                        glyph: Theme.icon(0xE8E2, 0xF0263)
                                        isIconGlyph: true
                                        tip: "Align right"
                                        enabled: root._hasTextTarget
                                        activeState: root._hasTextTarget && root._curAlign === "right"
                                        onClicked: if (root._activeCanvas) root._activeCanvas.applyTextStylePatch({ align: "right" })
                                    }
                                    T.AbstractButton {
                                        id: ribbonColorBtn
                                        implicitWidth: 23
                                        implicitHeight: 21
                                        hoverEnabled: true
                                        focusPolicy: Qt.TabFocus
                                        enabled: root._hasTextTarget
                                        Accessible.name: "Text color"
                                        ToolTip.visible: hovered
                                        ToolTip.text: "Text color"
                                        onClicked: ribbonColorPopup.opened ? ribbonColorPopup.close() : ribbonColorPopup.open()
                                        background: Rectangle {
                                            radius: 3
                                            color: ribbonColorBtn.hovered && ribbonColorBtn.enabled ? Theme.hover : "transparent"
                                        }
                                        FocusRing {
                                            anchors.fill: parent
                                            visible: ribbonColorBtn.activeFocus
                                            radius: 3
                                        }
                                        contentItem: Item {
                                            opacity: ribbonColorBtn.enabled ? 1.0 : 0.45
                                            Text {
                                                text: "A"
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                anchors.top: parent.top
                                                font { family: Theme.fontFamily; pixelSize: 11; bold: true }
                                                color: Theme.textPrimary
                                            }
                                            Rectangle {
                                                width: 14
                                                height: 3
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                anchors.bottom: parent.bottom
                                                anchors.bottomMargin: 2
                                                color: (root._curColor && root._curColor.length > 0) ? root._curColor : Theme.textPrimary
                                            }
                                        }
                                        Popup {
                                            id: ribbonColorPopup
                                            y: ribbonColorBtn.height + 4
                                            x: -70
                                            padding: 6
                                            focus: true
                                            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                                            onOpened: {
                                                const first = ribbonColorRepeater.itemAt(0)
                                                if (first) first.forceActiveFocus()
                                            }
                                            background: Rectangle {
                                                color: Theme.surface
                                                border.color: Theme.outline
                                                border.width: 1
                                                radius: 6
                                            }
                                            contentItem: Grid {
                                                columns: 5
                                                spacing: 4
                                                Repeater {
                                                    id: ribbonColorRepeater
                                                    model: TextFormatting.colorSwatches()
                                                    delegate: T.AbstractButton {
                                                        id: rswBtn
                                                        required property var modelData
                                                        implicitWidth: 22
                                                        implicitHeight: 22
                                                        hoverEnabled: true
                                                        focusPolicy: Qt.StrongFocus
                                                        Accessible.name: modelData.label
                                                        ToolTip.visible: hovered || activeFocus
                                                        ToolTip.text: modelData.label
                                                        background: Rectangle {
                                                            radius: 3
                                                            color: rswBtn.modelData.hex === "" ? Theme.textPrimary : rswBtn.modelData.hex
                                                            border.color: (rswBtn.activeFocus || root._curColor === rswBtn.modelData.hex) ? Theme.accent : Theme.outline
                                                            border.width: (rswBtn.activeFocus || root._curColor === rswBtn.modelData.hex) ? 2 : 1
                                                        }
                                                        onClicked: {
                                                            ribbonColorPopup.close()
                                                            if (root._activeCanvas) root._activeCanvas.applyTextStylePatch({ color: modelData.hex })
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        GroupDivider {}

                        RibbonGroup {
                            title: "Arrange"
                            GridLayout {
                                columns: root.collapsed ? 4 : 2
                                columnSpacing: 2
                                rowSpacing: 1
                                Layout.alignment: Qt.AlignVCenter
                                RibbonButton {
                                    id: alignBtn
                                    iconSource: "icons/align.svg"
                                    label: "Align"
                                    tip: "Align selected atoms"
                                    sizeMode: "middle"
                                    hasDropdown: true
                                    compact: root.collapsed
                                    enabled: Selection.hasAtoms(root.win.activeSketch, 2) && !root._isBusy
                                    onClicked: alignMenu.popup(alignBtn, 0, alignBtn.height)
                                    Menu {
                                        id: alignMenu
                                        MenuItem { text: "Align left edges"; onTriggered: { if (root.win.activeSketch) root.win.activeSketch.alignAtoms("left"); root._afterCommand() } }
                                        MenuItem { text: "Align right edges"; onTriggered: { if (root.win.activeSketch) root.win.activeSketch.alignAtoms("right"); root._afterCommand() } }
                                        MenuItem { text: "Align top edges"; onTriggered: { if (root.win.activeSketch) root.win.activeSketch.alignAtoms("top"); root._afterCommand() } }
                                        MenuItem { text: "Align bottom edges"; onTriggered: { if (root.win.activeSketch) root.win.activeSketch.alignAtoms("bottom"); root._afterCommand() } }
                                    }
                                }
                                RibbonButton {
                                    id: rotateBtn
                                    iconSource: "icons/transform-rotate.svg"
                                    label: "Rotate"
                                    tip: "Rotate 90° clockwise (arrow for options)"
                                    sizeMode: "middle"
                                    hasDropdown: true
                                    isSplit: true
                                    compact: root.collapsed
                                    enabled: Selection.hasAtoms(root.win.activeSketch, 2) && !root._isBusy
                                    onClicked: {
                                        if (root.win.activeSketch) root.win.activeSketch.transformSelection("rotate_cw")
                                        root._afterCommand()
                                    }
                                    onDropdownClicked: rotateMenu.popup(rotateBtn, 0, rotateBtn.height)
                                    Menu {
                                        id: rotateMenu
                                        MenuItem { text: "Rotate 90° clockwise"; onTriggered: { if (root.win.activeSketch) root.win.activeSketch.transformSelection("rotate_cw"); root._afterCommand() } }
                                        MenuItem { text: "Rotate 90° counter-clockwise"; onTriggered: { if (root.win.activeSketch) root.win.activeSketch.transformSelection("rotate_ccw"); root._afterCommand() } }
                                    }
                                }
                                RibbonButton {
                                    id: distBtn
                                    iconSource: "icons/distribute.svg"
                                    label: "Distribute"
                                    tip: "Distribute selected atoms"
                                    sizeMode: "middle"
                                    hasDropdown: true
                                    compact: root.collapsed
                                    enabled: Selection.hasAtoms(root.win.activeSketch, 3) && !root._isBusy
                                    onClicked: distMenu.popup(distBtn, 0, distBtn.height)
                                    Menu {
                                        id: distMenu
                                        MenuItem { text: "Distribute horizontally"; onTriggered: { if (root.win.activeSketch) root.win.activeSketch.distributeAtoms("horizontal"); root._afterCommand() } }
                                        MenuItem { text: "Distribute vertically"; onTriggered: { if (root.win.activeSketch) root.win.activeSketch.distributeAtoms("vertical"); root._afterCommand() } }
                                    }
                                }
                                RibbonButton {
                                    id: flipBtn
                                    iconSource: "icons/transform-flip-h.svg"
                                    label: "Flip"
                                    tip: "Flip horizontally (arrow for options)"
                                    sizeMode: "middle"
                                    hasDropdown: true
                                    isSplit: true
                                    compact: root.collapsed
                                    enabled: Selection.hasAtoms(root.win.activeSketch, 2) && !root._isBusy
                                    onClicked: {
                                        if (root.win.activeSketch) root.win.activeSketch.transformSelection("flip_h")
                                        root._afterCommand()
                                    }
                                    onDropdownClicked: flipMenu.popup(flipBtn, 0, flipBtn.height)
                                    Menu {
                                        id: flipMenu
                                        MenuItem { text: "Flip horizontally"; onTriggered: { if (root.win.activeSketch) root.win.activeSketch.transformSelection("flip_h"); root._afterCommand() } }
                                        MenuItem { text: "Flip vertically"; onTriggered: { if (root.win.activeSketch) root.win.activeSketch.transformSelection("flip_v"); root._afterCommand() } }
                                    }
                                }
                            }
                        }

                        GroupDivider {}

                        RibbonGroup {
                            title: "Document"
                            GridLayout {
                                columns: root.collapsed ? 3 : 2
                                columnSpacing: 4
                                rowSpacing: 1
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
                                    Layout.preferredWidth: root.collapsed ? 168 : 172
                                    implicitHeight: root.collapsed ? 24 : 19
                                    font { pixelSize: 11; family: Theme.fontFamily }
                                    model: SettingsService.presetNames
                                    enabled: !root._isBusy
                                    Accessible.name: "Drawing style"
                                    ToolTip.visible: hovered
                                    ToolTip.text: "Drawing style"
                                    readonly property string _matchedName: (root._activeSketch && root._activeSketch.drawingStyleMap)
                                        ? SettingsService.matchingPresetName(root._activeSketch.getDrawingStyle())
                                        : SettingsService.defaultNewDocumentPreset
                                    displayText: _matchedName !== "" ? _matchedName : "Custom"
                                    onActivated: {
                                        if (root._activeSketch) {
                                            const styleObj = SettingsService.presetDrawingStyleJson(currentText)
                                            if (styleObj && styleObj.bondLength > 0) {
                                                root._activeSketch.applyDrawingStyleWithRescale(styleObj, true)
                                            }
                                        }
                                        root._afterCommand()
                                    }
                                }
                                Binding {
                                    target: drawingStyleCombo
                                    property: "currentIndex"
                                    value: Math.max(0, SettingsService.presetNames.indexOf(drawingStyleCombo._matchedName))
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
                                    Layout.preferredWidth: root.collapsed ? 96 : 172
                                    implicitHeight: root.collapsed ? 24 : 19
                                    font { pixelSize: 11; family: Theme.fontFamily }
                                    model: ["Absolute", "Relative"]
                                    enabled: !root._isBusy
                                    Accessible.name: "Stereo flag"
                                    ToolTip.visible: hovered
                                    ToolTip.text: "Document stereo flag"
                                    onActivated: { if (root.win && root.win.activeSketch) root.win.activeSketch.setStereoFlags(currentIndex === 0 ? "abs" : "rel", 0); root._afterCommand() }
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
                                    Layout.preferredWidth: root.collapsed ? 90 : 172
                                    implicitHeight: root.collapsed ? 24 : 19
                                    font { pixelSize: 11; family: Theme.fontFamily }
                                    model: PageSizes.names()
                                    enabled: !root._isBusy
                                    displayText: root.win ? PageSizes.label(root.win.pageMm.w, root.win.pageMm.h) : currentText
                                    Accessible.name: "Page size"
                                    ToolTip.visible: hovered
                                    ToolTip.text: "Page size"
                                    onActivated: { if (root.win) root.win.choosePageSize(currentText); root._afterCommand() }
                                }
                                Binding {
                                    target: pageSizeCombo
                                    property: "currentIndex"
                                    value: root.win ? PageSizes.names().indexOf(PageSizes.nameFor(root.win.pageMm.w, root.win.pageMm.h)) : 0
                                }
                            }
                        }
                    }

                    // ── STRUCTURE TAB ────────────────────────────────────
                    RowLayout {
                        id: structureRow
                        visible: root.activeTab === "Structure"
                        height: ribbonFlick.height
                        spacing: 3

                        RibbonGroup {
                            title: "Clean"
                            RibbonButton {
                                iconSource: "icons/clean.svg"
                                label: "Clean 2D"
                                tip: root._scTip("Clean 2D" + (root._hasChemSel ? " (selection)" : ""), "app.clean_2d")
                                compact: root.collapsed
                                enabled: !root._isBusy
                                onClicked: { root.win.executeStructureOp("clean2d"); root._afterCommand() }
                            }
                            RibbonButton {
                                iconSource: "icons/layout.svg"
                                label: "Layout"
                                tip: "Layout whole structure"
                                compact: root.collapsed
                                enabled: !root._isBusy
                                onClicked: { root.win.executeStructureOp("layout"); root._afterCommand() }
                            }
                        }

                        GroupDivider {}

                        RibbonGroup {
                            title: "Transform"
                            RibbonButton {
                                id: standardizeBtn
                                iconSource: "icons/analyse.svg"
                                label: "Standardize"
                                tip: "Standardize structure (arrow for normalize, dearomatize, ionize, R-groups)"
                                hasDropdown: true
                                isSplit: true
                                compact: root.collapsed
                                enabled: !root._isBusy
                                onClicked: { root.win.executeStructureOp("standardize"); root._afterCommand() }
                                onDropdownClicked: standardizeMenu.popup(standardizeBtn, 0, standardizeBtn.height)
                                Menu {
                                    id: standardizeMenu
                                    MenuItem { text: "Standardize" + (root._hasChemSel ? " (selection)" : ""); onTriggered: { root.win.executeStructureOp("standardize"); root._afterCommand() } }
                                    MenuItem { text: "Normalize" + (root._hasChemSel ? " (selection)" : ""); onTriggered: { root.win.executeStructureOp("normalize"); root._afterCommand() } }
                                    MenuItem { text: "Dearomatize" + (root._hasChemSel ? " (selection)" : ""); onTriggered: { root.win.executeStructureOp("dearomatize"); root._afterCommand() } }
                                    MenuItem { text: "Ionize at pH…" + (root._hasChemSel ? " (selection)" : ""); onTriggered: { root.win.ionizeDialog.open(); root._afterCommand() } }
                                    MenuSeparator {}
                                    MenuItem { text: "Layout Selected"; enabled: Selection.hasAtoms(root.win.activeSketch, 1); onTriggered: { root.win.executeStructureOp("layoutSelected"); root._afterCommand() } }
                                    MenuItem { text: root._scTip("R-Groups…", "app.rgroups"); onTriggered: { root.win.executeStructureOp("rgroups"); root._afterCommand() } }
                                }
                            }
                            GridLayout {
                                columns: (root.collapsed || !root._reduce2) ? 3 : 1
                                rowSpacing: 1
                                columnSpacing: 1
                                Layout.alignment: Qt.AlignVCenter
                                RibbonButton {
                                    iconSource: "icons/arom.svg"
                                    label: "Aromatize"
                                    tip: "Aromatize" + (root._hasChemSel ? " (selection)" : "")
                                    sizeMode: root._reduce2 ? "middle" : "large"
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: { root.win.executeStructureOp("aromatize"); root._afterCommand() }
                                }
                                RibbonButton {
                                    id: explicitHBtn
                                    iconSource: "icons/explicit-hydrogens.svg"
                                    label: "Explicit H"
                                    tip: "Add explicit hydrogens (arrow to remove)"
                                    hasDropdown: true
                                    isSplit: true
                                    sizeMode: root._reduce2 ? "middle" : "large"
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: { root.win.executeStructureOp("unfoldH"); root._afterCommand() }
                                    onDropdownClicked: explicitHMenu.popup(explicitHBtn, 0, explicitHBtn.height)
                                    Menu {
                                        id: explicitHMenu
                                        MenuItem { text: "Add Explicit H" + (root._hasChemSel ? " (selection)" : ""); onTriggered: { root.win.executeStructureOp("unfoldH"); root._afterCommand() } }
                                        MenuItem { text: "Remove Explicit H" + (root._hasChemSel ? " (selection)" : ""); onTriggered: { root.win.executeStructureOp("foldH"); root._afterCommand() } }
                                    }
                                }
                                RibbonButton {
                                    id: tautomersBtn
                                    iconSource: "icons/tautomers.svg"
                                    label: "Tautomers"
                                    tip: "Enumerate tautomers (arrow for canonical tautomer)"
                                    hasDropdown: true
                                    isSplit: true
                                    sizeMode: root._reduce2 ? "middle" : "large"
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: { root.win.executeStructureOp("enumerate_tautomers"); root._afterCommand() }
                                    onDropdownClicked: tautomersMenu.popup(tautomersBtn, 0, tautomersBtn.height)
                                    Menu {
                                        id: tautomersMenu
                                        MenuItem { text: "Enumerate Tautomers…" + (root._hasChemSel ? " (selection)" : ""); onTriggered: { root.win.executeStructureOp("enumerate_tautomers"); root._afterCommand() } }
                                        MenuItem { text: "Canonical Tautomer" + (root._hasChemSel ? " (selection)" : ""); onTriggered: { root.win.executeStructureOp("canonical_tautomer"); root._afterCommand() } }
                                    }
                                }
                            }
                        }

                        GroupDivider {}

                        RibbonGroup {
                            title: "Stereochemistry"
                            GridLayout {
                                columns: (root.collapsed || !root._reduce1) ? 3 : 1
                                rowSpacing: 1
                                columnSpacing: 1
                                Layout.alignment: Qt.AlignVCenter
                                RibbonButton {
                                    iconSource: "icons/invert-stereo.svg"
                                    label: "Invert Stereo"
                                    tip: "Invert stereocenter(s) R/S or flip enantiomer"
                                    sizeMode: root._reduce1 ? "middle" : "large"
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: { root.win.executeStructureOp("invert_stereo"); root._afterCommand() }
                                }
                                RibbonButton {
                                    id: stereoGroupBtn
                                    iconSource: "icons/stereo-group.svg"
                                    label: "Stereo Group"
                                    tip: "Assign V3000 enhanced stereo group (ABS / AND / OR)"
                                    hasDropdown: true
                                    sizeMode: root._reduce1 ? "middle" : "large"
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: stereoGroupMenu.popup(stereoGroupBtn, 0, stereoGroupBtn.height)
                                    Menu {
                                        id: stereoGroupMenu
                                        MenuItem { text: "Absolute (ABS)"; onTriggered: { root.win.applyStereoGroup("abs", 0); root._afterCommand() } }
                                        MenuSeparator {}
                                        MenuItem { text: "AND Enantiomer (&1)"; onTriggered: { root.win.applyStereoGroup("and", 1); root._afterCommand() } }
                                        MenuItem { text: "AND Enantiomer (&2)"; onTriggered: { root.win.applyStereoGroup("and", 2); root._afterCommand() } }
                                        MenuSeparator {}
                                        MenuItem { text: "OR Epimer (or1)"; onTriggered: { root.win.applyStereoGroup("or", 1); root._afterCommand() } }
                                        MenuItem { text: "OR Epimer (or2)"; onTriggered: { root.win.applyStereoGroup("or", 2); root._afterCommand() } }
                                    }
                                }
                                RibbonButton {
                                    iconSource: "icons/stereoisomers.svg"
                                    label: "Stereo isomers"
                                    tip: "Enumerate stereoisomers for unassigned centers and E/Z bonds" + (root._hasChemSel ? " (selection)" : "")
                                    sizeMode: root._reduce1 ? "middle" : "large"
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: { root.win.executeStructureOp("enumerate_stereoisomers"); root._afterCommand() }
                                }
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
                                onClicked: { root.win.executeStructureOp("iupac_name"); root._afterCommand() }
                            }
                            RibbonButton {
                                iconSource: "icons/name-to-structure.svg"
                                label: "Name \u2192 Struct"
                                tip: "Convert chemical name, condensed formula, or molecular formula to 2D structure"
                                compact: root.collapsed
                                enabled: !root._isBusy
                                onClicked: { root.win.openNameToStructure(); root._afterCommand() }
                            }
                            GridLayout {
                                columns: root.collapsed ? 2 : 1
                                rowSpacing: 1
                                columnSpacing: 2
                                Layout.alignment: Qt.AlignVCenter
                                RibbonButton {
                                    iconSource: "icons/check.svg"
                                    label: "Validate"
                                    tip: root._scTip("Validate structure" + (root._hasChemSel ? " (selection)" : ""), "app.validate")
                                    sizeMode: "middle"
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: { root.win.executeStructureOp("check"); root._afterCommand() }
                                }
                                RibbonButton {
                                    iconSource: "icons/search.svg"
                                    label: "SMARTS"
                                    tip: "Search substructure (SMARTS)"
                                    sizeMode: "middle"
                                    compact: root.collapsed
                                    onClicked: { root.win.executeStructureOp("smartsSearch"); root._afterCommand() }
                                }
                            }
                        }
                    }

                    // ── REACTION TAB ─────────────────────────────────────
                    RowLayout {
                        id: reactionRow
                        visible: root.activeTab === "Reaction"
                        height: ribbonFlick.height
                        spacing: 3

                        RibbonGroup {
                            title: "Arrows & Plus"
                            RibbonButton {
                                id: arrowStyleBtn
                                iconSource: "icons/reaction-arrow-open-angle.svg"
                                label: "Arrow Style"
                                tip: "Activate reaction arrow (arrow to pick style)"
                                hasDropdown: true
                                isSplit: true
                                compact: root.collapsed
                                activeState: !!(root.win.activeCanvas && root.win.activeCanvas.currentTool === "RXN_ARROW" && root.win.activeCanvas.currentArrowMode !== "curved-mechanism")
                                onClicked: {
                                    if (root.win.activeCanvas) {
                                        if (root.win.activeCanvas.currentArrowMode === "curved-mechanism") {
                                            root.win.activeCanvas.currentArrowMode = ""
                                            if (root.win.activeCanvas.currentTool !== "RXN_ARROW")
                                                root.win.selectTool("RXN_ARROW")
                                        } else {
                                            root.win.selectTool("RXN_ARROW")
                                        }
                                    }
                                    root._afterCommand()
                                }
                                onDropdownClicked: arrowStyleMenu.popup(arrowStyleBtn, 0, arrowStyleBtn.height)
                                Menu {
                                    id: arrowStyleMenu
                                    function _pick(mode) {
                                        if (root.win.activeCanvas) {
                                            root.win.activeCanvas.currentArrowMode = mode
                                            if (root.win.activeCanvas.currentTool !== "RXN_ARROW")
                                                root.win.selectTool("RXN_ARROW")
                                        }
                                        root._afterCommand()
                                    }
                                    MenuItem { text: "Filled Triangle"; onTriggered: arrowStyleMenu._pick("filled-triangle") }
                                    MenuItem { text: "Open Angle"; onTriggered: arrowStyleMenu._pick("open-angle") }
                                    MenuItem { text: "Retrosynthetic"; onTriggered: arrowStyleMenu._pick("retrosynthetic") }
                                    MenuItem { text: "Equilibrium (\u2194)"; onTriggered: arrowStyleMenu._pick("equilibrium-FF") }
                                    MenuItem { text: "Equilibrium (\u21CC)"; onTriggered: arrowStyleMenu._pick("equilibrium-FH") }
                                }
                            }
                            GridLayout {
                                columns: root.collapsed ? 3 : 1
                                rowSpacing: 1
                                columnSpacing: 2
                                Layout.alignment: Qt.AlignVCenter
                                RibbonButton {
                                    iconSource: "icons/reaction-arrow-elliptical-arc-arrow-filled-triangle.svg"
                                    label: "Curved Arrow"
                                    tip: "Curved electron-pushing mechanism arrow"
                                    sizeMode: "middle"
                                    compact: root.collapsed
                                    activeState: !!(root.win.activeCanvas && root.win.activeCanvas.currentTool === "RXN_ARROW" && root.win.activeCanvas.currentArrowMode === "curved-mechanism")
                                    onClicked: {
                                        if (!root.win.activeCanvas) return
                                        if (root.win.activeCanvas.currentTool === "RXN_ARROW" && root.win.activeCanvas.currentArrowMode === "curved-mechanism") {
                                            root.win.selectTool("SELECT")
                                        } else {
                                            root.win.activeCanvas.currentArrowMode = "curved-mechanism"
                                            if (root.win.activeCanvas.currentTool !== "RXN_ARROW") {
                                                root.win.selectTool("RXN_ARROW")
                                            } else {
                                                root.win.activeCanvas.forceActiveFocus()
                                            }
                                        }
                                        root._afterCommand()
                                    }
                                }
                                RibbonButton {
                                    iconSource: "icons/reaction-arrow-multitail.svg"
                                    label: "Multi-tail"
                                    tip: "Multi-tail reaction arrow"
                                    sizeMode: "middle"
                                    compact: root.collapsed
                                    activeState: !!(root.win.activeCanvas && root.win.activeCanvas.currentTool === "MULTITAIL_ARROW")
                                    onClicked: { root.win.selectTool("MULTITAIL_ARROW"); root._afterCommand() }
                                }
                                RibbonButton {
                                    iconSource: "icons/reaction-plus.svg"
                                    label: "Reaction +"
                                    tip: "Insert reaction plus sign"
                                    sizeMode: "middle"
                                    compact: root.collapsed
                                    activeState: !!(root.win.activeCanvas && root.win.activeCanvas.currentTool === "RXN_PLUS")
                                    onClicked: { root.win.selectTool("RXN_PLUS"); root._afterCommand() }
                                }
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
                                onClicked: { if (root.win.activeSketch && root.win.beginJob()) root.win.activeSketch.requestSerialize("automap"); root._afterCommand() }
                            }
                            GridLayout {
                                columns: root.collapsed ? 2 : 1
                                rowSpacing: 1
                                columnSpacing: 2
                                Layout.alignment: Qt.AlignVCenter
                                RibbonButton {
                                    iconSource: "icons/clear.svg"
                                    label: "Clear Map"
                                    tip: "Clear reaction atom mapping"
                                    sizeMode: "middle"
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: { if (root.win.activeSketch && root.win.beginJob()) root.win.activeSketch.requestSerialize("clear_mapping"); root._afterCommand() }
                                }
                                RibbonButton {
                                    iconSource: "icons/check.svg"
                                    label: "Reacting Centers"
                                    tip: "Correct reacting centers from mapping"
                                    sizeMode: "middle"
                                    compact: root.collapsed
                                    enabled: !root._isBusy
                                    onClicked: { if (root.win.activeSketch && root.win.beginJob()) root.win.activeSketch.requestSerialize("correct_reacting_centers"); root._afterCommand() }
                                }
                            }
                        }

                        GroupDivider {}

                        RibbonGroup {
                            title: "Balance & Table"
                            RibbonButton {
                                iconSource: "icons/check-balance.svg"
                                label: "Check Balance"
                                tip: "Check reaction atom and charge balance"
                                compact: root.collapsed
                                enabled: !root._isBusy
                                onClicked: { root.win.checkReactionBalance(); root._afterCommand() }
                            }
                            RibbonButton {
                                iconSource: "icons/stoichiometry-table.svg"
                                label: "Stoich Table"
                                tip: "Toggle editable reaction stoichiometry calculator"
                                compact: root.collapsed
                                activeState: !!(root.win && root.win.stoichiometryPanelVisible)
                                onClicked: { root.win.stoichiometryPanelVisible = !root.win.stoichiometryPanelVisible; root._afterCommand() }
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
                                onClicked: { root.win.gridSaveDialog.open(); root._afterCommand() }
                            }
                        }
                    }

                    // ── ANALYSIS TAB ─────────────────────────────────────
                    RowLayout {
                        id: analysisRow
                        visible: root.activeTab === "Analysis"
                        height: ribbonFlick.height
                        spacing: 3

                        RibbonGroup {
                            title: "Mass Spectrometry"
                            RibbonButton {
                                iconSource: "icons/analyse.svg"
                                label: "Spectrum Viewer"
                                tip: root._scTip("Toggle Spectrum Viewer", "app.spectrum_viewer")
                                compact: root.collapsed
                                activeState: !!(root.win && root.win.msPanelVisible)
                                onClicked: { root.win.msPanelVisible = !root.win.msPanelVisible; root._afterCommand() }
                            }
                            GridLayout {
                                columns: root.collapsed ? 3 : 1
                                rowSpacing: 1
                                columnSpacing: 2
                                Layout.alignment: Qt.AlignVCenter
                                RibbonButton {
                                    iconSource: "icons/open.svg"
                                    label: "Import Spectrum"
                                    tip: "Import mzML / MGF / DTA / MSP"
                                    sizeMode: "middle"
                                    compact: root.collapsed
                                    enabled: !(root.win.activeSketch && root.win.activeSketch.ms && root.win.activeSketch.ms.busy)
                                    onClicked: { root.win.fileDialogsGroup.msOpenDialog.open(); root._afterCommand() }
                                }
                                RibbonButton {
                                    iconSource: "icons/save.svg"
                                    label: "Export mzML"
                                    sizeMode: "middle"
                                    compact: root.collapsed
                                    enabled: !!(root.win.activeSketch && root.win.activeSketch.ms && root.win.activeSketch.ms.hasExperiment && !root.win.activeSketch.ms.busy)
                                    onClicked: { root.win.fileDialogsGroup.msExportDialog.open(); root._afterCommand() }
                                }
                                RibbonButton {
                                    iconSource: "icons/clear.svg"
                                    label: "Clear Spectrum"
                                    sizeMode: "middle"
                                    compact: root.collapsed
                                    enabled: !!(root.win.activeSketch && root.win.activeSketch.ms && root.win.activeSketch.ms.hasExperiment && !root.win.activeSketch.ms.busy)
                                    onClicked: { if (root.win.activeSketch && root.win.activeSketch.ms) root.win.activeSketch.ms.clearExperiment(); root._afterCommand() }
                                }
                            }
                        }

                        GroupDivider {}

                        RibbonGroup {
                            title: "Compare & Bio"
                            RibbonButton {
                                iconSource: "icons/search.svg"
                                label: "Compare Sim."
                                tip: "Compare Similarity"
                                compact: root.collapsed
                                onClicked: { root.win.similarityDialog.open(); root._afterCommand() }
                            }
                            RibbonButton {
                                iconSource: "icons/biopolymer.svg"
                                label: "Biopolymer"
                                tip: root._scTip("Biopolymer Workspace", "app.biopolymer")
                                compact: root.collapsed
                                activeState: !!(root.win && root.win.biopolymerWorkspaceVisible)
                                onClicked: { root.win.toggleBiopolymerWorkspace(); root._afterCommand() }
                            }
                        }

                        GroupDivider {}

                        RibbonGroup {
                            title: "Settings"
                            RibbonButton {
                                iconSource: "icons/layout.svg"
                                label: "Drawing Settings"
                                compact: root.collapsed
                                onClicked: { root.win.settingsDialogsGroup.settingsDialog.open(); root._afterCommand() }
                            }
                            RibbonButton {
                                iconSource: "icons/settings.svg"
                                label: "Options"
                                tip: root._scTip("Application Options", "app.options")
                                compact: root.collapsed
                                onClicked: { root.win.openAppOptions(0); root._afterCommand() }
                            }
                        }
                    }

                    // ── VIEW TAB ─────────────────────────────────────────
                    RowLayout {
                        id: viewRow
                        visible: root.activeTab === "View"
                        height: ribbonFlick.height
                        spacing: 3

                        RibbonGroup {
                            title: "Zoom"
                            RibbonButton {
                                iconSource: "icons/fit.svg"
                                label: "Fit Screen"
                                tip: root._scTip("Fit to screen", "app.fit_screen")
                                compact: root.collapsed
                                enabled: !!(root.win && root.win.activeCanvas)
                                onClicked: { if (root.win.activeCanvas) root.win.activeCanvas.fitToMolecule(); root._afterCommand() }
                            }
                            GridLayout {
                                columns: root.collapsed ? 3 : 1
                                rowSpacing: 1
                                columnSpacing: 2
                                Layout.alignment: Qt.AlignVCenter
                                RibbonButton {
                                    iconSource: "icons/zoom-in.svg"
                                    label: "Zoom In"
                                    sizeMode: "middle"
                                    compact: root.collapsed
                                    onClicked: { root.win.zoomLevel = Math.min(3.0, root.win.zoomLevel + 0.1); root._afterCommand() }
                                }
                                RibbonButton {
                                    iconSource: "icons/zoom-out.svg"
                                    label: "Zoom Out"
                                    sizeMode: "middle"
                                    compact: root.collapsed
                                    onClicked: { root.win.zoomLevel = Math.max(0.1, root.win.zoomLevel - 0.1); root._afterCommand() }
                                }
                                RibbonButton {
                                    iconSource: "icons/fit.svg"
                                    label: "Reset 100%"
                                    sizeMode: "middle"
                                    compact: root.collapsed
                                    onClicked: { root.win.zoomLevel = 1.0; root._afterCommand() }
                                }
                            }
                        }

                        GroupDivider {}

                        RibbonGroup {
                            title: "Display"
                            RibbonButton {
                                iconSource: "icons/stoichiometry-table.svg"
                                label: "Properties Pane"
                                compact: root.collapsed
                                activeState: !!(root.win.uiSettings && root.win.uiSettings.panelState === "docked")
                                onClicked: { root.win.uiSettings.panelState = (root.win.uiSettings.panelState === "docked" ? "collapsed" : "docked"); root._afterCommand() }
                            }
                            GridLayout {
                                columns: root.collapsed ? 4 : 2
                                rowSpacing: 1
                                columnSpacing: 4
                                Layout.alignment: Qt.AlignVCenter
                                RibbonButton {
                                    iconSource: "icons/arom.svg"
                                    label: "CPK Colors"
                                    sizeMode: "middle"
                                    compact: root.collapsed
                                    activeState: !!(root._activeSketch && !root._activeSketch.docMonochrome)
                                    onClicked: {
                                        if (root.win) root.win.toggleDocumentCpkColors()
                                        root._afterCommand()
                                    }
                                }
                                RibbonButton {
                                    iconSource: "icons/explicit-hydrogens.svg"
                                    label: "Show H"
                                    tip: "Show Hydrogens"
                                    sizeMode: "middle"
                                    compact: root.collapsed
                                    activeState: !!(root._activeSketch && root._activeSketch.docShowExplicitH)
                                    onClicked: {
                                        if (root._activeSketch) {
                                            const nextH = !root._activeSketch.docShowExplicitH
                                            root._activeSketch.setDrawingStyle({ showExplicitH: nextH })
                                        }
                                        root._afterCommand()
                                    }
                                }
                                RibbonButton {
                                    iconSource: "icons/layout.svg"
                                    label: "Rulers"
                                    tip: "Toggle horizontal and vertical rulers"
                                    sizeMode: "middle"
                                    compact: root.collapsed
                                    activeState: !!(root.win && root.win.rulersVisible)
                                    onClicked: {
                                        if (root.win) root.win.rulersVisible = !root.win.rulersVisible
                                        root._afterCommand()
                                    }
                                }
                                RibbonButton {
                                    id: ribbonLayoutBtn
                                    iconSource: "icons/layout.svg"
                                    label: "Ribbon Layout"
                                    tip: "Choose Classic, Single-Line, or Show Tabs Only"
                                    sizeMode: "middle"
                                    hasDropdown: true
                                    compact: root.collapsed
                                    onClicked: ribbonModeMenu.popup(ribbonLayoutBtn, 0, ribbonLayoutBtn.height)
                                }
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
                    implicitWidth: 22
                    implicitHeight: 22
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
                        text: Theme.icon(0xE712, 0xF01D8)
                        color: Theme.textSecondary
                        font { pixelSize: 13; family: Theme.fontIcons }
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    Menu {
                        id: overflowMenu
                        MenuItem { text: "Scroll Left"; enabled: ribbonFlick.contentX > 0; onTriggered: ribbonFlick.contentX = Math.max(0, ribbonFlick.contentX - 240) }
                        MenuItem { text: "Scroll Right"; enabled: ribbonFlick.contentX < ribbonFlick.contentWidth - ribbonFlick.width; onTriggered: ribbonFlick.contentX = Math.min(ribbonFlick.contentWidth - ribbonFlick.width, ribbonFlick.contentX + 240) }
                        MenuSeparator {}
                        MenuItem { text: "Classic Ribbon"; onTriggered: root._setMode("classic") }
                        MenuItem { text: "Single-Line Ribbon"; onTriggered: root._setMode("simplified") }
                        MenuItem { text: "Show Tabs Only"; onTriggered: root._setMode("minimized") }
                    }
                }

                // Collapse / expand chevron anchored at bottom-right (expanded) or right (single-line)
                T.AbstractButton {
                    id: collapseBtn
                    Layout.alignment: root.collapsed ? Qt.AlignVCenter : Qt.AlignBottom
                    Layout.bottomMargin: root.collapsed ? 0 : 2
                    implicitWidth: 22
                    implicitHeight: 22
                    hoverEnabled: true
                    focusPolicy: Qt.TabFocus
                    Accessible.role: Accessible.Button
                    Accessible.name: root.collapsed ? "Expand Ribbon" : "Collapse to Single-Line Ribbon"
                    Accessible.onPressAction: if (enabled) clicked()
                    Keys.onReturnPressed: if (enabled) clicked()
                    Keys.onEnterPressed: if (enabled) clicked()
                    ToolTip.text: root.isMinimized
                        ? "Pin Classic Ribbon (right-click for options)"
                        : (root.collapsed ? "Expand Classic Ribbon (right-click for options)" : "Switch to Single-Line Ribbon (right-click for options)")
                    ToolTip.visible: hovered
                    ToolTip.delay: 500
                    onClicked: {
                        if (root.isMinimized) root._setMode("classic")
                        else root._setMode(root.collapsed ? "classic" : "simplified")
                    }

                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.RightButton
                        onClicked: (mouse) => {
                            mouse.accepted = true
                            ribbonModeMenu.popup(collapseBtn, -120, collapseBtn.height)
                        }
                    }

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
                        text: root.collapsed ? Theme.icon(0xE70D, 0xF0140) : Theme.icon(0xE70E, 0xF0143)
                        color: Theme.textSecondary
                        font { pixelSize: 11; family: Theme.fontIcons }
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }
    }
}
