import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore

AnchoredPicker {
    id: root
    width: 536
    height: 560
    title: "Browse SDF Records"

    property alias model: recordList.model
    property int recordCount: 0

    signal recordChosen(int index)
    signal findScaffoldRequested()
    signal decomposeRequested()
    signal decomposePerMoleculeRequested()
    signal rankBySimilarityRequested()
    signal alignToScaffoldRequested()
    signal exportGridRequested()
    signal exportBatchFileRequested()

    ColumnLayout {
        anchors.fill: parent
        spacing: 6

        Label {
            Layout.fillWidth: true
            text: root.recordCount > 500
                  ? "Showing first 500 of " + root.recordCount + " records"
                  : root.recordCount + " records"
            font.pixelSize: Theme.fontSizeLabel
            color: Theme.textSecondary
            horizontalAlignment: Text.AlignHCenter
            visible: root.recordCount > 1
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 6
            rowSpacing: 4
            visible: root.recordCount > 1

            Button {
                Layout.fillWidth: true
                implicitHeight: 26
                topPadding: 2
                bottomPadding: 2
                text: "Find Common Scaffold"
                onClicked: root.findScaffoldRequested()
            }
            Button {
                Layout.fillWidth: true
                implicitHeight: 26
                topPadding: 2
                bottomPadding: 2
                text: "Align to Common Scaffold"
                onClicked: root.alignToScaffoldRequested()
            }
            Button {
                Layout.fillWidth: true
                implicitHeight: 26
                topPadding: 2
                bottomPadding: 2
                text: "Decompose to R-Groups"
                onClicked: root.decomposeRequested()
            }
            Button {
                Layout.fillWidth: true
                implicitHeight: 26
                topPadding: 2
                bottomPadding: 2
                text: "Per-Molecule R-Groups"
                onClicked: root.decomposePerMoleculeRequested()
            }
            Button {
                Layout.fillWidth: true
                implicitHeight: 26
                topPadding: 2
                bottomPadding: 2
                text: "Rank by Similarity"
                onClicked: root.rankBySimilarityRequested()
            }
            Button {
                Layout.fillWidth: true
                implicitHeight: 26
                topPadding: 2
                bottomPadding: 2
                text: "Export Image Grid…"
                onClicked: root.exportGridRequested()
            }
            Button {
                Layout.fillWidth: true
                Layout.columnSpan: 2
                implicitHeight: 26
                topPadding: 2
                bottomPadding: 2
                text: "Export Batch to File…"
                onClicked: root.exportBatchFileRequested()
            }
        }

        GridView {
            id: recordList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            readonly property int columns: Math.max(2, Math.floor((width - 6) / 162))
            cellWidth: Math.floor((width - 6) / columns)
            cellHeight: 124
            cacheBuffer: 480
            model: []
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            delegate: Item {
                id: recWrap
                required property var modelData
                required property int index
                width: recordList.cellWidth
                height: recordList.cellHeight

                ThumbnailGridItem {
                    anchors.fill: parent
                    anchors.margins: 3
                    label: recWrap.modelData.label || ("#" + (recWrap.modelData.index + 1))
                    imgKey: recWrap.modelData.imgKey || ""
                    thumbData: recWrap.modelData.thumb || null
                    onClicked: {
                        root.recordChosen(recWrap.modelData.index)
                        root.close()
                    }
                }
            }
        }
    }
}
