import QtQuick
import QtQuick.Controls
import Sketch.App

// Modal, centered task dialog — the shared base for every "form + OK/Cancel"
// dialog in this app (previously each one repeated `modal: true` and
// `anchors.centerIn: parent` on its own root Dialog). Deliberately minimal:
// it does not auto-inject a status label into contentItem/footer, since that
// slot varies per dialog's own layout — callers that want the optional
// statusText/statusColor idiom place a Label bound to them in their own
// layout, same as BiopolymerDialog's existing local statusLabel already does.
Dialog {
    id: root
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    anchors.centerIn: parent

    padding: 16
    topPadding: 8
    bottomPadding: 12
    font.family: Theme.fontFamily
    font.pixelSize: 13

    palette.window: Theme.surface
    palette.windowText: Theme.textPrimary
    palette.base: Theme.surface
    palette.alternateBase: Theme.paneBackground
    palette.text: Theme.textPrimary
    palette.button: Theme.paneBackground
    palette.buttonText: Theme.textPrimary
    palette.brightText: Theme.textPrimary
    palette.placeholderText: Theme.textTertiary
    palette.light: Theme.hover
    palette.mid: Theme.outline
    palette.dark: Theme.outline
    palette.accent: Theme.accent
    palette.highlight: Theme.accent
    palette.highlightedText: Theme.isDark ? "#0F1419" : "#FFFFFF"

    header: Label {
        text: root.title
        visible: root.title !== ""
        topPadding: 14
        bottomPadding: 4
        leftPadding: 16
        rightPadding: 16
        elide: Label.ElideRight
        color: Theme.textPrimary
        font.family: Theme.fontFamily
        font.pixelSize: 16
        font.weight: Font.DemiBold
    }

    footer: DialogButtonBox {
        id: ftrBox
        visible: count > 0
        alignment: Qt.AlignRight
        spacing: 8
        topPadding: 10
        bottomPadding: 10
        leftPadding: 16
        rightPadding: 16

        function _syncPrimaryHighlights() {
            const primary = [Dialog.Ok, Dialog.Save, Dialog.SaveAll, Dialog.Open, Dialog.Yes, Dialog.YesToAll, Dialog.Apply, Dialog.Retry]
            for (let i = 0; i < primary.length; ++i) {
                const b = ftrBox.standardButton(primary[i])
                if (b) b.highlighted = true
            }
        }
        Component.onCompleted: Qt.callLater(_syncPrimaryHighlights)
        onStandardButtonsChanged: Qt.callLater(_syncPrimaryHighlights)
        onCountChanged: Qt.callLater(_syncPrimaryHighlights)

        Connections {
            target: root
            function onAboutToShow() { ftrBox._syncPrimaryHighlights() }
            function onStandardButtonsChanged() { Qt.callLater(ftrBox._syncPrimaryHighlights) }
        }

        delegate: Button {
            implicitHeight: 28
            topPadding: 3
            bottomPadding: 3
            implicitWidth: Math.max(80, implicitContentWidth + leftPadding + rightPadding)
        }

        background: Item {
            implicitHeight: 48
            Rectangle {
                height: 1
                width: parent.width
                color: Theme.outline
            }
            Rectangle {
                x: 1
                y: 1
                width: parent.width - 2
                height: parent.height - 2
                color: Theme.paneBackground
                bottomLeftRadius: 7
                bottomRightRadius: 7
            }
        }
    }

    property string statusText: ""
    property color statusColor: Theme.textSecondary
    property bool busy: false
}
