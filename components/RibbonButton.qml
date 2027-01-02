import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Templates as T
import QtQuick.Effects
import Sketch.App

T.AbstractButton {
    id: root

    property string iconSource: ""
    property string label: ""
    property string tip: root.label
    property bool hasDropdown: false
    property bool isSplit: false
    property bool compact: false
    property bool activeState: false
    property bool horizontalInExpanded: false
    property string sizeMode: "large" // "large" | "middle" | "small"

    signal dropdownClicked()

    readonly property string effectiveMode: root.compact
        ? "compact"
        : ((root.horizontalInExpanded || root.sizeMode === "middle")
           ? "middle"
           : (root.sizeMode === "small" ? "small" : "large"))
    readonly property bool isInline: effectiveMode !== "large"
    readonly property bool showSplit: root.isSplit && root.hasDropdown

    function _wrapTwoLines(s) {
        if (!s || s.indexOf("\n") >= 0 || s.length <= 7 || s.indexOf(" ") < 0) return s
        const mid = s.length / 2
        let best = -1
        let bestDist = 1e9
        for (let i = 0; i < s.length; ++i) {
            if (s.charAt(i) === " ") {
                const d = Math.abs(i - mid)
                if (d < bestDist) {
                    bestDist = d
                    best = i
                }
            }
        }
        return best > 0 ? (s.slice(0, best) + "\n" + s.slice(best + 1)) : s
    }

    implicitWidth: {
        if (effectiveMode === "small") return root.hasDropdown ? 32 : 22
        if (effectiveMode === "middle") return inlineRow.implicitWidth + 10 + (showSplit ? 14 : 0)
        if (effectiveMode === "compact") return inlineRow.implicitWidth + 10 + (showSplit ? 14 : 0)
        return Math.max(48, Math.ceil(expandedCol.implicitWidth) + 14)
    }
    implicitHeight: {
        if (effectiveMode === "compact") return 26
        if (effectiveMode === "middle" || effectiveMode === "small") return 20
        return 64
    }
    hoverEnabled: true
    focusPolicy: Qt.TabFocus

    Accessible.role: root.hasDropdown ? Accessible.ButtonMenu : Accessible.Button
    Accessible.name: root.label
    Accessible.onPressAction: if (root.enabled) root.clicked()

    Keys.onReturnPressed: if (root.enabled) root.clicked()
    Keys.onEnterPressed: if (root.enabled) root.clicked()
    Keys.onSpacePressed: if (root.enabled) root.clicked()
    Keys.onDownPressed: (event) => {
        if (root.enabled && root.hasDropdown) {
            event.accepted = true
            if (root.isSplit) root.dropdownClicked()
            else root.clicked()
        }
    }

    background: Rectangle {
        radius: Theme.radiusControl
        color: root.down && root.enabled ? Theme.pressed
               : root.activeState ? Theme.selected
               : (root.hovered && root.enabled ? Theme.hover : "transparent")
        border.color: Theme.accent
        border.width: root.activeState ? 1 : 0
        Behavior on color { ColorAnimation { duration: Theme.effectiveDurationFast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easingDecelerate } }

        // Visual divider between primary zone and dropdown zone on SplitButtons
        Rectangle {
            visible: root.showSplit && !root.isInline && root.enabled && (root.hovered || splitCaretMouse.containsMouse)
            anchors {
                left: parent.left
                right: parent.right
                bottom: parent.bottom
                bottomMargin: 14
                leftMargin: 3
                rightMargin: 3
            }
            height: 1
            color: Theme.outline
        }
        Rectangle {
            visible: root.showSplit && root.isInline && root.enabled && (root.hovered || inlineSplitCaretMouse.containsMouse)
            anchors {
                top: parent.top
                bottom: parent.bottom
                right: parent.right
                rightMargin: 14
                topMargin: 2
                bottomMargin: 2
            }
            width: 1
            color: Theme.outline
        }
    }

    contentItem: Item {
        // Large button: 24x24 icon above smart 2-line wrapped label (+ optional bottom split caret zone)
        ColumnLayout {
            id: expandedCol
            anchors {
                top: parent.top
                topMargin: root.showSplit ? 2 : 3
                horizontalCenter: parent.horizontalCenter
            }
            visible: !root.isInline
            spacing: root.showSplit ? 1 : 2

            Item {
                Layout.alignment: Qt.AlignHCenter
                visible: root.iconSource !== ""
                Layout.preferredWidth: root.showSplit ? 22 : 24
                Layout.preferredHeight: root.showSplit ? 22 : 24
                Image {
                    id: largeIconImg
                    anchors.fill: parent
                    visible: !Theme.isDark
                    source: root.iconSource !== "" ? "../" + root.iconSource : ""
                    sourceSize: Qt.size(Math.round((root.showSplit ? 22 : 24) * (Screen.devicePixelRatio || 1)),
                                        Math.round((root.showSplit ? 22 : 24) * (Screen.devicePixelRatio || 1)))
                    opacity: root.enabled ? 1.0 : Theme.disabledOpacity
                }
                MultiEffect {
                    anchors.fill: largeIconImg
                    visible: Theme.isDark
                    source: largeIconImg
                    brightness: 1.0
                    colorization: 1.0
                    colorizationColor: !root.enabled ? Theme.textTertiary : (root.activeState ? Theme.accent : Theme.textPrimary)
                    opacity: root.enabled ? 1.0 : Theme.disabledOpacity
                }
            }

            Text {
                Layout.alignment: Qt.AlignHCenter
                textFormat: Text.PlainText
                // A large split button's caret zone takes the label's second line, so its
                // label stays on one line ("Explicit H" wrapped and was clipped by the caret).
                text: root.showSplit
                    ? root.label
                    : (root.hasDropdown
                       ? (root._wrapTwoLines(root.label) + " \u25BE")
                       : root._wrapTwoLines(root.label))
                color: !root.enabled ? Theme.textTertiary
                       : root.activeState ? Theme.accent : Theme.textPrimary
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignTop
                wrapMode: Text.NoWrap
                lineHeight: 0.92
                font { pixelSize: 11; family: Theme.fontFamily }
            }
        }

        // SplitButton bottom caret zone (large mode)
        Item {
            visible: root.showSplit && !root.isInline
            anchors {
                left: parent.left
                right: parent.right
                bottom: parent.bottom
            }
            height: 14
            Rectangle {
                anchors.fill: parent
                radius: Theme.radiusControl
                color: splitCaretMouse.pressed ? Theme.pressed
                       : (splitCaretMouse.containsMouse && root.enabled ? Theme.hover : "transparent")
            }
            Text {
                anchors.centerIn: parent
                textFormat: Text.PlainText
                text: "\u25BE"
                color: !root.enabled ? Theme.textTertiary : Theme.textSecondary
                font { pixelSize: 9; family: Theme.fontFamily }
            }
            MouseArea {
                id: splitCaretMouse
                anchors.fill: parent
                hoverEnabled: true
                enabled: root.enabled
                onClicked: (mouse) => {
                    mouse.accepted = true
                    root.dropdownClicked()
                }
            }
        }

        // Inline modes: middle (20px), compact (26px), small (icon-only 20px)
        RowLayout {
            id: inlineRow
            anchors {
                left: parent.left
                leftMargin: root.effectiveMode === "small" ? 4 : 5
                right: root.showSplit ? inlineSplitZone.left : parent.right
                rightMargin: root.showSplit ? 2 : (root.effectiveMode === "small" ? 4 : 5)
                verticalCenter: parent.verticalCenter
            }
            visible: root.isInline
            spacing: root.effectiveMode === "compact" ? 4 : 3

            Item {
                Layout.alignment: Qt.AlignVCenter
                visible: root.iconSource !== ""
                Layout.preferredWidth: root.effectiveMode === "compact" ? 16 : 15
                Layout.preferredHeight: root.effectiveMode === "compact" ? 16 : 15
                Image {
                    id: inlineIconImg
                    anchors.fill: parent
                    visible: !Theme.isDark
                    source: root.iconSource !== "" ? "../" + root.iconSource : ""
                    sourceSize: Qt.size(Math.round((root.effectiveMode === "compact" ? 16 : 15) * (Screen.devicePixelRatio || 1)),
                                        Math.round((root.effectiveMode === "compact" ? 16 : 15) * (Screen.devicePixelRatio || 1)))
                    opacity: root.enabled ? 1.0 : Theme.disabledOpacity
                }
                MultiEffect {
                    anchors.fill: inlineIconImg
                    visible: Theme.isDark
                    source: inlineIconImg
                    brightness: 1.0
                    colorization: 1.0
                    colorizationColor: !root.enabled ? Theme.textTertiary : (root.activeState ? Theme.accent : Theme.textPrimary)
                    opacity: root.enabled ? 1.0 : Theme.disabledOpacity
                }
            }

            Text {
                Layout.alignment: Qt.AlignVCenter
                visible: root.effectiveMode !== "small"
                textFormat: Text.PlainText
                text: root.label
                color: !root.enabled ? Theme.textTertiary
                       : root.activeState ? Theme.accent : Theme.textPrimary
                font { pixelSize: root.effectiveMode === "compact" ? 12 : 11; family: Theme.fontFamily }
            }

            Text {
                Layout.alignment: Qt.AlignVCenter
                visible: !root.showSplit && root.hasDropdown
                textFormat: Text.PlainText
                text: "\u25BE"
                color: !root.enabled ? Theme.textTertiary : Theme.textSecondary
                font { pixelSize: 9; family: Theme.fontFamily }
            }
        }

        // SplitButton right caret zone (inline modes)
        Item {
            id: inlineSplitZone
            visible: root.showSplit && root.isInline
            anchors {
                top: parent.top
                bottom: parent.bottom
                right: parent.right
            }
            width: 14
            Rectangle {
                anchors.fill: parent
                radius: Theme.radiusControl
                color: inlineSplitCaretMouse.pressed ? Theme.pressed
                       : (inlineSplitCaretMouse.containsMouse && root.enabled ? Theme.hover : "transparent")
            }
            Text {
                anchors.centerIn: parent
                textFormat: Text.PlainText
                text: "\u25BE"
                color: !root.enabled ? Theme.textTertiary : Theme.textSecondary
                font { pixelSize: 9; family: Theme.fontFamily }
            }
            MouseArea {
                id: inlineSplitCaretMouse
                anchors.fill: parent
                hoverEnabled: true
                enabled: root.enabled
                onClicked: (mouse) => {
                    mouse.accepted = true
                    root.dropdownClicked()
                }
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
