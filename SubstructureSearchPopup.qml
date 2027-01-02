import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

AnchoredPicker {
    id: root
    width: 340
    height: 144
    title: "Search Substructure (SMARTS)"

    signal searchRequested(string smarts)
    signal clearRequested()

    property string statusText: ""
    property bool statusIsError: false

    onOpened: {
        root.statusText = ""
        root.statusIsError = false
        smartsInput.forceActiveFocus()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 6

        TextField {
            id: smartsInput
            Layout.fillWidth: true
            implicitHeight: 28
            topPadding: 3
            bottomPadding: 3
            placeholderText: "e.g. c1ccccc1 (aromatic ring)"
            onAccepted: root.searchRequested(text)
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Button {
                text: "Search"
                implicitHeight: 28
                topPadding: 3
                bottomPadding: 3
                onClicked: root.searchRequested(smartsInput.text)
            }
            Button {
                text: "Clear"
                implicitHeight: 28
                topPadding: 3
                bottomPadding: 3
                onClicked: { root.clearRequested(); root.statusText = ""; root.statusIsError = false }
            }
            Item { Layout.fillWidth: true }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: root.statusText
            color: root.statusIsError ? Theme.error : Theme.textSecondary
            font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily }
        }
    }
}
