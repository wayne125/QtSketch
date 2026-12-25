import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Templates as T
import Sketch.App

T.AbstractButton {
    id: root

    property string iconSource: ""
    property string label: ""
    property string tip: root.label
    property bool hasDropdown: false
    property bool compact: false
    property bool activeState: false
    property bool horizontalInExpanded: false

    readonly property bool isInline: root.compact || root.horizontalInExpanded

    implicitWidth: isInline
                   ? (inlineRow.implicitWidth + (compact ? 14 : 16))
                   : Math.max(50, expandedCol.implicitWidth + 14)
    implicitHeight: compact ? 28 : (horizontalInExpanded ? 24 : 68)
    hoverEnabled: true
    focusPolicy: Qt.TabFocus

    Accessible.role: Accessible.Button
    Accessible.name: root.label
    Accessible.onPressAction: root.clicked()

    Keys.onReturnPressed: if (root.enabled) root.clicked()
    Keys.onEnterPressed: if (root.enabled) root.clicked()
    Keys.onSpacePressed: if (root.enabled) root.clicked()

    background: Rectangle {
        radius: Theme.radiusControl
        color: root.down && root.enabled ? Theme.pressed
               : root.activeState ? Theme.selected
               : (root.hovered && root.enabled ? Theme.hover : "transparent")
        border.color: Theme.accent
        border.width: root.activeState ? 1 : 0
        Behavior on color { ColorAnimation { duration: Theme.effectiveDurationFast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easingDecelerate } }
    }

    contentItem: Item {
        // Expanded tall button (icon above full label + optional caret)
        ColumnLayout {
            id: expandedCol
            anchors.centerIn: parent
            visible: !root.isInline
            spacing: 3

            Image {
                Layout.alignment: Qt.AlignHCenter
                visible: root.iconSource !== ""
                source: root.iconSource !== "" ? "../" + root.iconSource : ""
                width: 20
                height: 20
                sourceSize: Qt.size(Math.round(20 * (Screen.devicePixelRatio || 1)),
                                    Math.round(20 * (Screen.devicePixelRatio || 1)))
                opacity: root.enabled ? 1.0 : Theme.disabledOpacity
            }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: 2

                Text {
                    textFormat: Text.PlainText
                    text: root.label
                    color: !root.enabled ? Theme.textTertiary
                           : root.activeState ? Theme.accent : Theme.textPrimary
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.NoWrap
                    font { pixelSize: 11; family: Theme.fontFamily }
                }

                Text {
                    visible: root.hasDropdown
                    textFormat: Text.PlainText
                    text: "\u25BE"
                    color: !root.enabled ? Theme.textTertiary : Theme.textSecondary
                    font { pixelSize: 10; family: Theme.fontFamily }
                }
            }
        }

        // Single-line / horizontal inline button (icon beside full label + optional caret)
        RowLayout {
            id: inlineRow
            anchors.centerIn: parent
            visible: root.isInline
            spacing: root.compact ? 4 : 6

            Image {
                Layout.alignment: Qt.AlignVCenter
                visible: root.iconSource !== ""
                source: root.iconSource !== "" ? "../" + root.iconSource : ""
                width: root.compact ? 15 : 16
                height: root.compact ? 15 : 16
                sourceSize: Qt.size(Math.round((root.compact ? 15 : 16) * (Screen.devicePixelRatio || 1)),
                                    Math.round((root.compact ? 15 : 16) * (Screen.devicePixelRatio || 1)))
                opacity: root.enabled ? 1.0 : Theme.disabledOpacity
            }

            Text {
                Layout.alignment: Qt.AlignVCenter
                textFormat: Text.PlainText
                text: root.label
                color: !root.enabled ? Theme.textTertiary
                       : root.activeState ? Theme.accent : Theme.textPrimary
                font { pixelSize: root.compact ? 11 : 12; family: Theme.fontFamily }
            }

            Text {
                Layout.alignment: Qt.AlignVCenter
                visible: root.hasDropdown
                textFormat: Text.PlainText
                text: "\u25BE"
                color: !root.enabled ? Theme.textTertiary : Theme.textSecondary
                font { pixelSize: 10; family: Theme.fontFamily }
            }
        }
    }

    FocusRing {
        anchors.fill: parent
        visible: root.activeFocus
        radius: Theme.radiusControl
    }

    ToolTip {
        text: root.tip
        visible: root.hovered && root.tip !== ""
        delay: 500
    }
}
