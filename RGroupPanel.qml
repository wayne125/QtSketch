import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "js/Selection.js" as Selection

TaskDialog {
    id: root
    title: "R-Groups"
    width: 680
    // Bound by MainWindow to the currently-active document's V8Process instance
    // (read-only lookups, e.g. findRGroup below) and its ChemCanvas (mutations,
    // routed through applyPropertyChange — the one documented mutation entry point).
    property var sketch: null
    property var canvas: null
    height: 430
    standardButtons: Dialog.Close

    // Looks up the live rgroup entry (number, range, resth, ifthen, members) for a given
    // R-number from sketch.primitives.rgroups, or null if that R-group isn't defined yet.
    function findRGroup(number) {
        if (!sketch || !sketch.primitives) return null
        const list = sketch.primitives.rgroups || []
        for (let i = 0; i < list.length; i++) {
            if (list[i].number === number) return list[i]
        }
        return null
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 6

        Text {
            text: "Define alternate substituents for R1-R8: draw a member structure as an unconnected fragment elsewhere on the canvas, select it, then click \"Add Selected\" under the matching R-group."
            wrapMode: Text.WordWrap
            color: Theme.textSecondary
            font { family: Theme.fontFamily; pixelSize: 12 }
            Layout.fillWidth: true
        }

        ListView {
            id: rgList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: 8
            spacing: 2
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            delegate: Rectangle {
                required property int index
                width: rgList.width - 8
                height: 34
                color: index % 2 === 0 ? Theme.background : "transparent"
                radius: 4

                property int rgNumber: index + 1
                property var rgEntry: root.findRGroup(rgNumber)

                RowLayout {
                    id: rowLayout
                    anchors.fill: parent
                    anchors.leftMargin: 6
                    anchors.rightMargin: 6
                    anchors.topMargin: 3
                    anchors.bottomMargin: 3
                    spacing: 6

                    Text {
                        text: "R" + rgNumber
                        color: Theme.rgroupColor
                        font { family: Theme.fontFamily; pixelSize: 13; weight: Font.DemiBold }
                        Layout.preferredWidth: 26
                    }

                    Button {
                        text: rgEntry ? "Remove Group" : "Define"
                        implicitHeight: 26
                        topPadding: 2
                        bottomPadding: 2
                        onClicked: {
                            if (!root.canvas) return
                            if (rgEntry) root.canvas.applyPropertyChange("rgroupDelete", rgNumber)
                            else root.canvas.applyPropertyChange("rgroupDefine", rgNumber)
                        }
                    }

                    TextField {
                        id: rgRangeInput
                        Layout.preferredWidth: 68
                        implicitHeight: 26
                        topPadding: 2
                        bottomPadding: 2
                        placeholderText: "Range"
                        enabled: rgEntry !== null
                        onEditingFinished: {
                            if (rgEntry && root.canvas) root.canvas.applyPropertyChange("rgroupLogic", rgNumber, { range: text.trim(), resth: rgEntry.resth, ifthen: rgEntry.ifthen })
                        }
                        Binding on text {
                            value: rgEntry ? rgEntry.range : ""
                            when: !rgRangeInput.activeFocus
                            restoreMode: Binding.RestoreNone
                        }
                    }

                    CheckBox {
                        id: rgResthCheck
                        text: "ResH"
                        implicitHeight: 24
                        topPadding: 1
                        bottomPadding: 1
                        enabled: rgEntry !== null
                        onToggled: {
                            if (rgEntry && root.canvas) root.canvas.applyPropertyChange("rgroupLogic", rgNumber, { range: rgEntry.range, resth: checked, ifthen: rgEntry.ifthen })
                        }
                        Binding on checked {
                            value: rgEntry ? rgEntry.resth : false
                            restoreMode: Binding.RestoreBindingOrValue
                        }
                    }

                    Text {
                        text: rgEntry ? (rgEntry.members.length + " member(s)") : "not defined"
                        color: Theme.textSecondary
                        font { family: Theme.fontFamily; pixelSize: 12 }
                        elide: Text.ElideRight
                        Layout.minimumWidth: 84
                        Layout.fillWidth: true
                    }

                    Button {
                        text: "Add Selected"
                        implicitHeight: 26
                        topPadding: 2
                        bottomPadding: 2
                        enabled: rgEntry !== null && root.canvas !== null && Selection.hasAtoms(sketch, 1)
                        onClicked: {
                            if (root.canvas) root.canvas.applyPropertyChange("rgroupAddMember", rgNumber)
                        }
                    }

                    Button {
                        text: "Remove Last"
                        implicitHeight: 26
                        topPadding: 2
                        bottomPadding: 2
                        enabled: rgEntry !== null && root.canvas !== null && rgEntry.members.length > 0
                        onClicked: {
                            if (root.canvas && rgEntry && rgEntry.members.length > 0)
                                root.canvas.applyPropertyChange("rgroupRemoveMember", rgNumber, rgEntry.members[rgEntry.members.length - 1].fragId)
                        }
                    }
                }
            }
        }
    }
}
