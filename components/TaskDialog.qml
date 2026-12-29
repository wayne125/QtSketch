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
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    anchors.centerIn: parent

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
    palette.highlight: Theme.accent
    palette.highlightedText: "#FFFFFF"

    property string statusText: ""
    property color statusColor: Theme.textSecondary
    property bool busy: false
}
