import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import Sketch.App

Rectangle {
    id: root

    function _sc(actionId) {
        return ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor(actionId) : ""
    }
    function _scTip(label, actionId) {
        return Theme.formatShortcutTip(label, root._sc(actionId))
    }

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
                    { id: "SELECT",          icon: "select.svg",          tip: root._scTip("Selection tool", "tool.select") },
                    { id: "SELECT_LASSO",    icon: "select-lasso.svg",    tip: root._scTip("Lasso select tool - freeform selection", "tool.lasso") },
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
                tip: root._scTip("Erase tool", "tool.erase")
                selected: root.currentTool === "ERASE"
                onClicked: root.toolSelected("ERASE")
            }
            IconCell {
                Layout.alignment: Qt.AlignHCenter
                iconSource: "icons/hand.svg"
                showAccentBar: true
                tip: root._scTip("Hand tool - drag to pan canvas", "tool.hand")
                selected: root.currentTool === "HAND"
                onClicked: root.toolSelected("HAND")
            }
            FlyoutToolButton {
                Layout.alignment: Qt.AlignHCenter
                settingsKey: "bonds"
                showAccentBar: true
                currentTool: root.currentTool
                variants: [
                    { id: "BOND_1",      icon: "single_bond.svg", tip: root._scTip("Single bond", "tool.bond_1") },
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
                tip: root._scTip("Draw carbon chain (drag)", "tool.chain")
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
                    { id: "TEMPLATE_BENZENE", icon: "template-0.svg", tip: root._scTip("Benzene", "tool.benzene") },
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
                tip: "Template Window — Functional Groups, Rings, Amino Acids, Sugars & Solvents (right-click for quick jump)"
                selected: root.currentTool.indexOf("FG_") === 0
                          || root.currentTool.indexOf("SS_") === 0
                          || (root.currentTool.indexOf("LIB_") === 0 && root.currentTool !== "LIB_Pyridine")
                          || root.currentTool.indexOf("USER_") === 0
                onClicked: {
                    if (templatesPopup.opened) templatesPopup.close()
                    if (root.win && root.win.openTemplateBrowser) {
                        root.win.openTemplateBrowser("")
                    } else {
                        templatesPopup.open()
                    }
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: templatesPopup.opened ? templatesPopup.close() : templatesPopup.open()
                }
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
                    { id: "TEXT",        icon: "text.svg",           tip: root._scTip("Text annotation (click canvas)", "tool.text") },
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
                    { id: "RXN_ARROW",       icon: "reaction-arrow-open-angle.svg", tip: root._scTip("Reaction Arrow", "tool.rxn_arrow") },
                    { id: "MULTITAIL_ARROW", icon: "reaction-arrow-multitail.svg",  tip: "Multi-tail Arrow" }
                ]
                onToolSelected: (id) => root.toolSelected(id)
            }
            IconCell {
                Layout.alignment: Qt.AlignHCenter
                iconSource: "icons/reaction-plus.svg"
                showAccentBar: true
                tip: root._scTip("Reaction Plus", "tool.rxn_plus")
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
                    if (root.win && root.win.openTemplateBrowser) {
                        root.win.openTemplateBrowser("Functional Groups")
                    }
                }
            }
            MenuItemRow {
                Layout.fillWidth: true
                iconSource: "template-lib.svg"
                text: "Template Library"
                onTriggered: {
                    templatesPopup.close()
                    if (root.win && root.win.openTemplateBrowser) {
                        root.win.openTemplateBrowser("L-Amino Acids")
                    }
                }
            }
            MenuItemRow {
                Layout.fillWidth: true
                iconSource: "salts-solvents.svg"
                text: "Salts & Solvents"
                onTriggered: {
                    templatesPopup.close()
                    if (root.win && root.win.openTemplateBrowser) {
                        root.win.openTemplateBrowser("Salts & Solvents")
                    }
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
}
