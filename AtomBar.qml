import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root

    property string currentTool: "SELECT"
    property bool embeddedInRail: false
    signal toolSelected(string toolId)

    readonly property var _quickAtomIds: ["ATOM_C", "ATOM_H", "ATOM_N", "ATOM_O", "ATOM_S", "ATOM_P", "ATOM_F", "ATOM_Cl", "ATOM_Br", "ATOM_I"]
    readonly property var _queryAtomIds: ["ATOM_A", "ATOM_AH", "ATOM_Q", "ATOM_QH", "ATOM_M", "ATOM_MH", "ATOM_X", "ATOM_XH"]
    readonly property var _rgroupIds: ["ATOM_R1", "ATOM_R2", "ATOM_R3", "ATOM_R4", "ATOM_R5", "ATOM_R6", "ATOM_R7", "ATOM_R8"]
    readonly property bool isCustomElement: root.currentTool.indexOf("ATOM_") === 0
                                            && root.currentTool !== "ATOM_ANY"
                                            && root._quickAtomIds.indexOf(root.currentTool) === -1
                                            && root._queryAtomIds.indexOf(root.currentTool) === -1
                                            && root._rgroupIds.indexOf(root.currentTool) === -1

    readonly property real _pad: embeddedInRail ? 2 : Theme.marginSmall
    color: "transparent"
    implicitHeight: embeddedInRail ? (atomGrid.implicitHeight + _pad * 2) : 0

    GridLayout {
        id: atomGrid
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

        Repeater {
            model: [
                { id: "ATOM_C",  symbol: "C",  tip: "Carbon" },
                { id: "ATOM_H",  symbol: "H",  tip: "Hydrogen" },
                { id: "ATOM_N",  symbol: "N",  tip: "Nitrogen" },
                { id: "ATOM_O",  symbol: "O",  tip: "Oxygen" },
                { id: "ATOM_S",  symbol: "S",  tip: "Sulfur" },
                { id: "ATOM_P",  symbol: "P",  tip: "Phosphorus" },
                { id: "ATOM_F",  symbol: "F",  tip: "Fluorine" },
                { id: "ATOM_Cl", symbol: "Cl", tip: "Chlorine" },
                { id: "ATOM_Br", symbol: "Br", tip: "Bromine" },
                { id: "ATOM_I",  symbol: "I",  tip: "Iodine" }
            ]
            delegate: IconCell {
                required property var modelData
                Layout.alignment: Qt.AlignHCenter
                glyph: modelData.symbol
                // Item #3 held: monochrome #1B1B1B atom letters on the left rail
                hasGlyphColorOverride: false
                showAccentBar: true
                tip: modelData.tip
                selected: root.currentTool === modelData.id
                onClicked: root.toolSelected(modelData.id)
            }
        }

        IconCell {
            Layout.alignment: Qt.AlignHCenter
            iconSource: "icons/period-table.svg"
            showAccentBar: true
            tip: "Periodic Table"
            selected: root.isCustomElement
            onClicked: root.toolSelected("ATOM_ANY")
        }

        FlyoutToolButton {
            Layout.alignment: Qt.AlignHCenter
            settingsKey: "rgroups"
            openLeft: false
            showAccentBar: true
            currentTool: root.currentTool
            variants: [
                { id: "ATOM_R1", icon: "R1", tip: "R-group R1" },
                { id: "ATOM_R2", icon: "R2", tip: "R-group R2" },
                { id: "ATOM_R3", icon: "R3", tip: "R-group R3" },
                { id: "ATOM_R4", icon: "R4", tip: "R-group R4" },
                { id: "ATOM_R5", icon: "R5", tip: "R-group R5" },
                { id: "ATOM_R6", icon: "R6", tip: "R-group R6" },
                { id: "ATOM_R7", icon: "R7", tip: "R-group R7" },
                { id: "ATOM_R8", icon: "R8", tip: "R-group R8" }
            ]
            onToolSelected: (id) => root.toolSelected(id)
        }

        FlyoutToolButton {
            Layout.alignment: Qt.AlignHCenter
            settingsKey: "queryAtoms"
            openLeft: false
            showAccentBar: true
            currentTool: root.currentTool
            variants: [
                { id: "ATOM_A",  icon: "A",  tip: "Any atom" },
                { id: "ATOM_AH", icon: "AH", tip: "Any atom including H" },
                { id: "ATOM_Q",  icon: "Q",  tip: "Any heteroatom" },
                { id: "ATOM_QH", icon: "QH", tip: "Heteroatom or H" },
                { id: "ATOM_M",  icon: "M",  tip: "Any metal" },
                { id: "ATOM_MH", icon: "MH", tip: "Metal or H" },
                { id: "ATOM_X",  icon: "X",  tip: "Any halogen" },
                { id: "ATOM_XH", icon: "XH", tip: "Halogen or H" }
            ]
            onToolSelected: (id) => root.toolSelected(id)
        }
    }
}
