import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Sketch.App
import "js/Selection.js" as Selection

Rectangle {
    id: root
    required property var win

    function _sc(actionId) {
        return ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor(actionId) : ""
    }
    function _scTip(label, actionId) {
        return Theme.formatShortcutTip(label, root._sc(actionId))
    }

    Layout.fillWidth: true
    Layout.preferredHeight: Theme.toolbarHeight + 6
    color: Theme.surface
    border {
        color: Theme.outline
        width: 1
    }

    Flickable {
        anchors.fill: parent
        contentWidth: Math.max(parent.width, mainToolbarRow.implicitWidth + 32)
        contentHeight: parent.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        RowLayout {
            id: mainToolbarRow
            anchors {
                top: parent.top
                bottom: parent.bottom
                left: parent.left
                leftMargin: 16
                rightMargin: 16
            }
        spacing: 4

        // FILE GROUP
        RowLayout {
            spacing: 4
            Repeater {
                model: [
                    { id: "OPEN", icon: "open.svg", label: "Open", actionId: "app.open" },
                    { id: "SAVE", icon: "save.svg", label: "Save", actionId: "app.save" }
                ]
                delegate: IconCell {
                    id: fileToolbarDelegate
                    required property var modelData
                    required property int index
                    Layout.alignment: Qt.AlignVCenter
                    iconSource: "icons/" + fileToolbarDelegate.modelData.icon
                    tip: root._scTip(fileToolbarDelegate.modelData.label, fileToolbarDelegate.modelData.actionId)
                    onClicked: {
                        if (fileToolbarDelegate.modelData.id === "SAVE") root.win.saveActive(false)
                        else if (fileToolbarDelegate.modelData.id === "OPEN") root.win.openDialog.open()
                    }
                }
            }
        }

        Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 24; color: Theme.outline; Layout.alignment: Qt.AlignVCenter; Layout.leftMargin: 4; Layout.rightMargin: 4 }

        // EDIT GROUP
        RowLayout {
            spacing: 4
            Repeater {
                model: [
                    { id: "UNDO", icon: "undo.svg", label: "Undo", actionId: "app.undo" },
                    { id: "REDO", icon: "redo.svg", label: "Redo", actionId: "app.redo" },
                    { id: "CUT", icon: "cut.svg", label: "Cut", actionId: "app.cut" },
                    { id: "COPY", icon: "copy.svg", label: "Copy", actionId: "app.copy" },
                    { id: "PASTE", icon: "paste.svg", label: "Paste", actionId: "app.paste" }
                ]
                delegate: IconCell {
                    id: editToolbarDelegate
                    required property var modelData
                    required property int index
                    Layout.alignment: Qt.AlignVCenter
                    iconSource: "icons/" + editToolbarDelegate.modelData.icon
                    tip: root._scTip(editToolbarDelegate.modelData.label, editToolbarDelegate.modelData.actionId)
                    enabled: {
                        if (editToolbarDelegate.modelData.id === "UNDO") return !!(root.win.activeCanvas && root.win.activeCanvas.canUndo)
                        if (editToolbarDelegate.modelData.id === "REDO") return !!(root.win.activeCanvas && root.win.activeCanvas.canRedo)
                        return !!root.win.activeCanvas
                    }
                    onClicked: {
                        if (!root.win.activeCanvas) return
                        if (editToolbarDelegate.modelData.id === "UNDO") root.win.activeCanvas.undo()
                        else if (editToolbarDelegate.modelData.id === "REDO") root.win.activeCanvas.redo()
                        else if (editToolbarDelegate.modelData.id === "COPY") root.win.activeCanvas.copySelection()
                        else if (editToolbarDelegate.modelData.id === "CUT") root.win.activeCanvas.cutSelection()
                        else if (editToolbarDelegate.modelData.id === "PASTE") root.win.activeCanvas.pasteSelection()
                    }
                }
            }
        }

        Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 24; color: Theme.outline; Layout.alignment: Qt.AlignVCenter; Layout.leftMargin: 4; Layout.rightMargin: 4 }

        // STRUCTURE GROUP
        Repeater {
            model: [
                { id: "clean2d",   icon: "clean.svg",        tip: "Clean 2D",           actionId: "app.clean_2d" },
                { id: "layout",    icon: "layout.svg",       tip: "Layout",             actionId: "" },
                { id: "aromatize", icon: "arom.svg",         tip: "Aromatize",          actionId: "" },
                { id: "check",     icon: "check.svg",        tip: "Validate structure", actionId: "app.validate" },
                { id: "rgroups",   icon: "rgroup-label.svg", tip: "R-Groups…",          actionId: "app.rgroups" }
            ]
            delegate: IconCell {
                id: structOpDelegate
                required property var modelData
                Layout.alignment: Qt.AlignVCenter
                iconSource: "icons/" + structOpDelegate.modelData.icon
                tip: {
                    const base = structOpDelegate.modelData.tip + ((
                        (structOpDelegate.modelData.id === "clean2d" ||
                         structOpDelegate.modelData.id === "aromatize" ||
                         structOpDelegate.modelData.id === "check") &&
                        Selection.hasChemistry(root.win.activeSketch)) ? " (selection)" : "")
                    return structOpDelegate.modelData.actionId
                        ? root._scTip(base, structOpDelegate.modelData.actionId)
                        : base
                }
                enabled: {
                    return structOpDelegate.modelData.id === "rgroups" || !root.win.isProcessing
                }
                onClicked: {
                    root.win.executeStructureOp(structOpDelegate.modelData.id)
                }
            }
        }

        Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 24; color: Theme.outline; Layout.alignment: Qt.AlignVCenter; Layout.leftMargin: 4; Layout.rightMargin: 4 }

        ToolButton {
            id: arrangeButton
            Layout.alignment: Qt.AlignVCenter
            implicitHeight: Theme.controlHeight
            leftPadding: 8
            rightPadding: 8
            text: "Arrange"
            Accessible.name: "Arrange"
            contentItem: Row {
                spacing: 4
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: "Arrange"
                    color: Theme.textPrimary
                    font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: Theme.icon(0xE70D, 0xF0140)
                    color: Theme.textSecondary
                    font { family: Theme.fontIcons; pixelSize: Theme.fontSizeCaption }
                }
            }
            onClicked: arrangeMenu.popup(arrangeButton, 0, arrangeButton.height)

            Menu {
                id: arrangeMenu
                MenuItem { text: "Align left edges";  enabled: Selection.hasAtoms(root.win.activeSketch, 2) && !root.win.isProcessing; onTriggered: if (root.win.activeSketch && !root.win.isProcessing) root.win.activeSketch.alignAtoms("left") }
                MenuItem { text: "Align right edges"; enabled: Selection.hasAtoms(root.win.activeSketch, 2) && !root.win.isProcessing; onTriggered: if (root.win.activeSketch && !root.win.isProcessing) root.win.activeSketch.alignAtoms("right") }
                MenuItem { text: "Align top edges";   enabled: Selection.hasAtoms(root.win.activeSketch, 2) && !root.win.isProcessing; onTriggered: if (root.win.activeSketch && !root.win.isProcessing) root.win.activeSketch.alignAtoms("top") }
                MenuItem { text: "Align bottom edges"; enabled: Selection.hasAtoms(root.win.activeSketch, 2) && !root.win.isProcessing; onTriggered: if (root.win.activeSketch && !root.win.isProcessing) root.win.activeSketch.alignAtoms("bottom") }
                MenuItem { text: "Distribute horizontally"; enabled: Selection.hasAtoms(root.win.activeSketch, 3) && !root.win.isProcessing; onTriggered: if (root.win.activeSketch && !root.win.isProcessing) root.win.activeSketch.distributeAtoms("horizontal") }
                MenuItem { text: "Distribute vertically";   enabled: Selection.hasAtoms(root.win.activeSketch, 3) && !root.win.isProcessing; onTriggered: if (root.win.activeSketch && !root.win.isProcessing) root.win.activeSketch.distributeAtoms("vertical") }
                MenuSeparator {}
                MenuItem { text: "Rotate selection 90° counter-clockwise"; enabled: Selection.hasAtoms(root.win.activeSketch, 2) && !root.win.isProcessing; onTriggered: if (root.win.activeSketch && !root.win.isProcessing) root.win.activeSketch.transformSelection("rotate_ccw") }
                MenuItem { text: "Rotate selection 90° clockwise";         enabled: Selection.hasAtoms(root.win.activeSketch, 2) && !root.win.isProcessing; onTriggered: if (root.win.activeSketch && !root.win.isProcessing) root.win.activeSketch.transformSelection("rotate_cw") }
                MenuItem { text: "Flip selection horizontally"; enabled: Selection.hasAtoms(root.win.activeSketch, 2) && !root.win.isProcessing; onTriggered: if (root.win.activeSketch && !root.win.isProcessing) root.win.activeSketch.transformSelection("flip_h") }
                MenuItem { text: "Flip selection vertically";   enabled: Selection.hasAtoms(root.win.activeSketch, 2) && !root.win.isProcessing; onTriggered: if (root.win.activeSketch && !root.win.isProcessing) root.win.activeSketch.transformSelection("flip_v") }
            }
        }
    } // end RowLayout
    } // end Flickable
}
