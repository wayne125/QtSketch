import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore

Rectangle {
    id: root

    property string currentTool: "SELECT"
    property var win: undefined
    property bool embeddedInRail: false
    // Bound by MainWindow to the currently-active document's V8Process instance.
    property var sketch: null

    signal toolSelected(string toolId)

    readonly property real _pad: embeddedInRail ? 2 : Theme.marginSmall
    color: "transparent"
    implicitHeight: embeddedInRail ? (toolColumn.implicitHeight + _pad * 2) : 0

    component PaletteDivider: Rectangle {
        Layout.fillWidth: true
        Layout.columnSpan: 2
        Layout.preferredHeight: 1
        Layout.topMargin: 2
        Layout.bottomMargin: 2
        color: Theme.outline
    }

    GridLayout {
        id: toolColumn
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
            topMargin: root._pad
            bottomMargin: root._pad
            leftMargin: root._pad
            rightMargin: root._pad
        }
        columns: 2
        columnSpacing: Theme.toolGridGap
        rowSpacing: Theme.toolGridGap

            // ── Select ───────────────────────────────────────────────────────
            FlyoutToolButton {
                Layout.alignment: Qt.AlignHCenter
                settingsKey: "select"
                showAccentBar: true
                currentTool: root.currentTool
                variants: [
                    { id: "SELECT",          icon: "select.svg",          tip: "Selection tool (S)" },
                    { id: "SELECT_LASSO",    icon: "select-lasso.svg",    tip: "Lasso select tool - freeform selection" },
                    { id: "SELECT_FRAGMENT", icon: "select-fragment.svg", tip: "Fragment Selection tool" },
                    { id: "SELECT_RING",     icon: "select-ring.svg",     tip: "Ring Selection tool" },
                    { id: "SELECT_CHAIN",    icon: "select-chain.svg",    tip: "Chain Selection tool" }
                ]
                onToolSelected: (id) => root.toolSelected(id)
            }
            IconCell {
                Layout.alignment: Qt.AlignHCenter
                iconSource: "icons/erase.svg"
                showAccentBar: true
                tip: "Erase tool (E)"
                selected: root.currentTool === "ERASE"
                onClicked: root.toolSelected("ERASE")
            }
            IconCell {
                Layout.alignment: Qt.AlignHCenter
                iconSource: "icons/hand.svg"
                showAccentBar: true
                tip: "Hand tool - drag to pan canvas (H)"
                selected: root.currentTool === "HAND"
                onClicked: root.toolSelected("HAND")
            }
            FlyoutToolButton {
                Layout.alignment: Qt.AlignHCenter
                settingsKey: "bonds"
                showAccentBar: true
                currentTool: root.currentTool
                variants: [
                    { id: "BOND_1",      icon: "single_bond.svg", tip: "Single bond (B)" },
                    { id: "BOND_2",      icon: "double_bond.svg", tip: "Double bond" },
                    { id: "BOND_3",      icon: "triple_bond.svg", tip: "Triple bond" },
                    { id: "BOND_UP",     icon: "up_bond.svg",     tip: "Wedge bond" },
                    { id: "BOND_DOWN",   icon: "down_bond.svg",   tip: "Dash bond" },
                    { id: "BOND_UPDOWN", icon: "updown_bond.svg", tip: "Wavy bond" }
                ]
                onToolSelected: (id) => root.toolSelected(id)
            }
            IconCell {
                Layout.alignment: Qt.AlignHCenter
                iconSource: "icons/chain.svg"
                showAccentBar: true
                tip: "Draw carbon chain (drag)"
                selected: root.currentTool === "CHAIN"
                onClicked: root.toolSelected("CHAIN")
            }
            FlyoutToolButton {
                Layout.alignment: Qt.AlignHCenter
                settingsKey: "rings"
                showAccentBar: true
                currentTool: root.currentTool
                variants: [
                    // template-N files are in Ketcher's palette order, not ring size:
                    // 0=benzene, 2=hexagon, 3=pentagon, 5=square, 4=triangle
                    { id: "TEMPLATE_BENZENE", icon: "template-0.svg", tip: "Benzene (R)" },
                    { id: "LIB_Pyridine",     icon: "pyridine.svg",   tip: "Pyridine" },
                    { id: "TEMPLATE_6",       icon: "template-2.svg", tip: "Cyclohexane" },
                    { id: "TEMPLATE_5",       icon: "template-3.svg", tip: "Cyclopentane" },
                    { id: "TEMPLATE_4",       icon: "template-5.svg", tip: "Cyclobutane" },
                    { id: "TEMPLATE_3",       icon: "template-4.svg", tip: "Cyclopropane" },
                    { id: "TEMPLATE_7",       icon: "template-6.svg", tip: "Cycloheptane" },
                    { id: "TEMPLATE_8",       icon: "template-7.svg", tip: "Cyclooctane" }
                ]
                onToolSelected: (id) => root.toolSelected(id)
            }
            IconCell {
                id: templatesBtn
                Layout.alignment: Qt.AlignHCenter
                iconSource: "icons/template-lib.svg"
                showAccentBar: true
                tip: "Templates"
                selected: root.currentTool.indexOf("FG_") === 0
                          || root.currentTool.indexOf("SS_") === 0
                          || (root.currentTool.indexOf("LIB_") === 0 && root.currentTool !== "LIB_Pyridine")
                          || root.currentTool.indexOf("USER_") === 0
                onClicked: templatesPopup.opened ? templatesPopup.close() : templatesPopup.open()
            }
            FlyoutToolButton {
                Layout.alignment: Qt.AlignHCenter
                settingsKey: "charge"
                showAccentBar: true
                currentTool: root.currentTool
                variants: [
                    { id: "CHARGE_PLUS",  icon: "charge-plus.svg",  tip: "Charge Plus" },
                    { id: "CHARGE_MINUS", icon: "charge-minus.svg", tip: "Charge Minus" }
                ]
                onToolSelected: (id) => root.toolSelected(id)
            }
            FlyoutToolButton {
                Layout.alignment: Qt.AlignHCenter
                settingsKey: "text"
                showAccentBar: true
                currentTool: root.currentTool
                variants: [
                    { id: "TEXT",        icon: "text.svg",           tip: "Text annotation (click canvas)" },
                    { id: "TEXT_NUMBER", icon: "text-numbering.svg", tip: "Auto-numbering annotation" }
                ]
                onToolSelected: (id) => root.toolSelected(id)
            }
            IconCell {
                Layout.alignment: Qt.AlignHCenter
                iconSource: "icons/add-image.svg"
                showAccentBar: true
                tip: "Insert image"
                selected: root.currentTool === "IMAGE"
                onClicked: root.toolSelected("IMAGE")
            }

            PaletteDivider {}

            // ── Reaction ─────────────────────────────────────────────────────
            FlyoutToolButton {
                Layout.alignment: Qt.AlignHCenter
                settingsKey: "arrows"
                showAccentBar: true
                currentTool: root.currentTool
                variants: [
                    { id: "RXN_ARROW",       icon: "reaction-arrow-open-angle.svg", tip: "Reaction Arrow" },
                    { id: "MULTITAIL_ARROW", icon: "reaction-arrow-multitail.svg",  tip: "Multi-tail Arrow" }
                ]
                onToolSelected: (id) => root.toolSelected(id)
            }
            IconCell {
                Layout.alignment: Qt.AlignHCenter
                iconSource: "icons/reaction-plus.svg"
                showAccentBar: true
                tip: "Reaction Plus"
                selected: root.currentTool === "RXN_PLUS"
                onClicked: root.toolSelected("RXN_PLUS")
            }
            IconCell {
                Layout.alignment: Qt.AlignHCenter
                iconSource: "icons/reaction-map.svg"
                showAccentBar: true
                tip: "Atom-Atom Mapping"
                selected: root.currentTool === "AAM"
                onClicked: root.toolSelected("AAM")
            }
    }

    Popup {
        id: templatesPopup
        parent: templatesBtn
        popupType: Popup.Item
        margins: 4
        x: templatesBtn.width + 4
        y: 0
        padding: Theme.marginMedium
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent

        background: Rectangle {
            color: Theme.surface
            border.color: Theme.outline
            border.width: 1
            radius: Theme.radiusSurface
        }

        contentItem: ColumnLayout {
            spacing: Theme.spacingSmall
            function close() { templatesPopup.close() }

            MenuItemRow {
                Layout.fillWidth: true
                iconSource: "generic-groups.svg"
                text: "Functional Groups"
                onTriggered: {
                    templatesPopup.close()
                    fgList.model = []
                    fgPopup.open()
                    if (sketch) sketch.requestFunctionalGroupsList()
                }
            }
            MenuItemRow {
                Layout.fillWidth: true
                iconSource: "salts-solvents.svg"
                text: "Salts & Solvents"
                onTriggered: {
                    templatesPopup.close()
                    saltsList.model = []
                    ssPopup.open()
                    if (sketch) sketch.requestSaltsAndSolventsList()
                }
            }
            MenuItemRow {
                Layout.fillWidth: true
                iconSource: "template-lib.svg"
                text: "Template Library"
                onTriggered: {
                    templatesPopup.close()
                    root._libraryAllItems = []
                    libGroupCombo.currentIndex = 0
                    libSearchField.text = ""
                    libItemList.model = []
                    libPopup.open()
                    if (sketch) sketch.requestTemplateLibraryList()
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Theme.outline
            }

            Text {
                text: "Saved"
                color: Theme.textSecondary
                font { pixelSize: Theme.fontSizeCaption; family: Theme.fontFamily }
            }

            Text {
                visible: !root.win || !root.win._userTemplates || root.win._userTemplates.length === 0
                text: "No saved templates"
                enabled: false
                color: Theme.textSecondary
                opacity: Theme.disabledOpacity
                font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily }
            }

            GridLayout {
                visible: !!(root.win && root.win._userTemplates && root.win._userTemplates.length > 0)
                columns: 3
                columnSpacing: Theme.toolGridGap
                rowSpacing: Theme.toolGridGap

                Repeater {
                    model: root.win ? root.win._userTemplates : []
                    IconCell {
                        Layout.alignment: Qt.AlignHCenter
                        glyph: modelData.name.substring(0, 2).toUpperCase()
                        tip: modelData.name
                        selected: root.currentTool === "USER_" + index
                        onClicked: {
                            root.toolSelected("USER_" + index)
                            templatesPopup.close()
                        }

                        Rectangle {
                            width: 11
                            height: 11
                            color: Theme.error
                            radius: 5.5
                            anchors.top: parent.top
                            anchors.right: parent.right
                            anchors.topMargin: -2
                            anchors.rightMargin: -2
                            visible: hovered
                            Text {
                                // Segoe Fluent Icons Dismiss (U+E8BB)
                                text: Theme.icon(0xE8BB, 0xF0156)
                                color: "white"
                                font { family: Theme.fontIcons; pixelSize: 7 }
                                anchors.centerIn: parent
                            }
                            MouseArea {
                                id: mouseAreaForDel
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: {
                                    if (root.win) {
                                        const deletedIdx = index
                                        if (root.currentTool.indexOf("USER_") === 0) {
                                            const activeIdx = parseInt(root.currentTool.substring(5), 10)
                                            if (activeIdx === deletedIdx) {
                                                root.toolSelected("SELECT")
                                            } else if (activeIdx > deletedIdx) {
                                                root.toolSelected("USER_" + (activeIdx - 1))
                                            }
                                        }
                                        root.win._userTemplates.splice(deletedIdx, 1)
                                        root.win.saveUserTemplates()
                                        var tmp = root.win._userTemplates
                                        root.win._userTemplates = []
                                        root.win._userTemplates = tmp
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    property var _saltsListData: []
    property var _libraryAllItems: []
    property var _libraryGroups: []
    property var _thumbnails: ({})
    // Bumped when the template catalog reloads; thumbnail request ids embed it so a late
    // reply computed from the previous catalog is ignored.
    property int _thumbEpoch: 0

    function _thumbReqId(kind, name) { return "thumb_" + kind + "_" + root._thumbEpoch + ":" + name }
    // Returns the template name when reqId (already known to start with prefix) belongs to the current epoch, else "".
    function _thumbName(reqId, prefix) {
        var rest = reqId.substring(prefix.length)
        var sep = rest.indexOf(":")
        if (sep < 0 || parseInt(rest.substring(0, sep)) !== root._thumbEpoch) return ""
        return rest.substring(sep + 1)
    }

    Connections {
        target: DocumentManager
        function onTemplateLibraryReloaded() {
            root._thumbEpoch++
            root._thumbnails = ({})
            if (fgPopup.opened) {
                fgList.model = []
                if (root.sketch) root.sketch.requestFunctionalGroupsList()
                else fgPopup.close()
            }
            if (ssPopup.opened) {
                saltsList.model = []
                if (root.sketch) root.sketch.requestSaltsAndSolventsList()
                else ssPopup.close()
            }
            if (libPopup.opened) {
                root._libraryAllItems = []
                libGroupCombo.currentIndex = 0
                libItemList.model = []
                if (root.sketch) root.sketch.requestTemplateLibraryList()
                else libPopup.close()
            }
        }
    }

    Connections {
        target: root.sketch
        function onStructureReady(reqId, data) {
            if (reqId === "salts") {
                try {
                    var items = JSON.parse(data)
                    var labels = []
                    for (var i = 0; i < items.length; ++i) labels.push(items[i].label)
                    saltsList.model = labels
                    for (var s = 0; s < labels.length; ++s) {
                        sketch.requestTemplateThumbnail(labels[s], root._thumbReqId("ss", labels[s]), "ss")
                    }
                } catch (e) {}
            } else if (reqId === "fg_list") {
                try {
                    var fgItems = JSON.parse(data)
                    var fgLabels = []
                    for (var j = 0; j < fgItems.length; ++j) fgLabels.push(fgItems[j].label)
                    fgList.model = fgLabels
                    // Request thumbnails for each FG
                    for (var t = 0; t < fgLabels.length; ++t) {
                        sketch.requestTemplateThumbnail(fgLabels[t], root._thumbReqId("fg", fgLabels[t]), "fg")
                    }
                } catch (e) {}
            } else if (reqId.indexOf("thumb_fg_") === 0) {
                try {
                    var name = root._thumbName(reqId, "thumb_fg_")
                    if (name === "") return
                    var thumb = JSON.parse(data)
                    var updated = Object.assign({}, root._thumbnails)
                    updated["fg:" + name] = thumb
                    root._thumbnails = updated
                } catch (e) {}
            } else if (reqId.indexOf("thumb_ss_") === 0) {
                try {
                    var name = root._thumbName(reqId, "thumb_ss_")
                    if (name === "") return
                    var thumb = JSON.parse(data)
                    var updated = Object.assign({}, root._thumbnails)
                    updated["ss:" + name] = thumb
                    root._thumbnails = updated
                } catch (e) {}
            } else if (reqId.indexOf("thumb_lib_") === 0) {
                try {
                    var name = root._thumbName(reqId, "thumb_lib_")
                    if (name === "") return
                    var thumb = JSON.parse(data)
                    var updated = Object.assign({}, root._thumbnails)
                    updated["lib:" + name] = thumb
                    root._thumbnails = updated
                } catch (e) {}
            } else if (reqId === "library_list") {
                try {
                    var libItems = JSON.parse(data)
                    root._libraryAllItems = libItems
                    // Collect unique groups preserving order
                    var seen = {}
                    var groups = ["All"]
                    for (var k = 0; k < libItems.length; ++k) {
                        var g = libItems[k].group || "Other"
                        if (!seen[g]) { seen[g] = true; groups.push(g) }
                    }
                    root._libraryGroups = groups
                    libGroupCombo.model = groups
                    libGroupCombo.currentIndex = 0
                    root._applyLibraryFilter()
                    for (var l = 0; l < libItems.length; ++l) {
                        sketch.requestTemplateThumbnail(libItems[l].label, root._thumbReqId("lib", libItems[l].label), "lib")
                    }
                } catch (e) {}
            }
        }
    }

    function _applyLibraryFilter() {
        var group = libGroupCombo.currentText
        var search = libSearchField.text.trim().toLowerCase()
        var all = root._libraryAllItems
        var filtered = []
        for (var i = 0; i < all.length; ++i) {
            if (group !== "All" && all[i].group !== group) continue
            if (search !== "" && all[i].label.toLowerCase().indexOf(search) === -1) continue
            filtered.push(all[i].label)
        }
        libItemList.model = filtered
    }

    AnchoredPicker {
        id: ssPopup
        width: 240
        height: 320
        title: "Salts & Solvents"
        loading: saltsList.count === 0

        GridView {
            id: saltsList
            anchors.fill: parent
            clip: true
            cellWidth: 110
            cellHeight: 48
            model: []
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            delegate: ThumbnailGridItem {
                required property string modelData
                required property int index
                label: modelData
                thumbData: root._thumbnails["ss:" + modelData] || null
                onClicked: {
                    root.toolSelected("SS_" + modelData)
                    ssPopup.close()
                }
            }
        }
    }

    AnchoredPicker {
        id: fgPopup
        width: 240
        height: 320
        title: "Functional Groups"
        loading: fgList.count === 0

        SegmentedControl {
            id: fgToggleRow
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.topMargin: 4
            anchors.leftMargin: 4
            model: ["Full structure", "Shortcut"]
            currentValue: AppController.fgFullStructure ? "Full structure" : "Shortcut"
            onValueSelected: (value) => { AppController.fgFullStructure = (value === "Full structure") }
        }

        GridView {
            id: fgList
            anchors.top: fgToggleRow.bottom
            anchors.topMargin: 4
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            clip: true
            cellWidth: 110
            cellHeight: 48
            model: []
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            delegate: ThumbnailGridItem {
                required property string modelData
                required property int index
                label: modelData
                thumbData: root._thumbnails["fg:" + modelData] || null
                onClicked: {
                    root.toolSelected("FG_" + modelData)
                    fgPopup.close()
                }
            }
        }
    }

    // Template Library popup — group filter + item list
    AnchoredPicker {
        id: libPopup
        width: 280
        height: 400
        title: "Template Library"
        loading: libItemList.count === 0

        ColumnLayout {
            anchors.fill: parent
            spacing: 4

            TextField {
                id: libSearchField
                Layout.fillWidth: true
                placeholderText: "Search templates…"
                font.pixelSize: Theme.fontSizeLabel
                onTextChanged: root._applyLibraryFilter()
            }

            ComboBox {
                id: libGroupCombo
                Layout.fillWidth: true
                model: ["All"]
                font.pixelSize: Theme.fontSizeLabel
                onCurrentTextChanged: root._applyLibraryFilter()
            }

            GridView {
                id: libItemList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                cellWidth: 110
                cellHeight: 48
                model: []
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                delegate: ThumbnailGridItem {
                    required property string modelData
                    required property int index
                    label: modelData
                    thumbData: root._thumbnails["lib:" + modelData] || null
                    onClicked: {
                        root.toolSelected("LIB_" + modelData)
                        libPopup.close()
                    }
                }
            }
        }
    }

}
