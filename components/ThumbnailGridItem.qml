import QtQuick
import QtQuick.Templates as T
import Sketch.App
import "../js/ThumbnailPainter.js" as ThumbnailPainter

// Reusable chemical structure card delegate backed primarily by C++ RenderScene
// ("image://chem/<imgKey>") with uniform-aspect Canvas fallback when imgKey is empty.
T.AbstractButton {
    id: root

    property string label: ""
    property string subtitle: ""
    property string imgKey: ""
    property var thumbData: null
    property bool selected: false
    property bool deletable: false

    signal deleteRequested()

    implicitWidth: 144
    implicitHeight: 120
    hoverEnabled: true
    focusPolicy: Qt.TabFocus

    Accessible.role: Accessible.Button
    Accessible.name: root.label

    Keys.onReturnPressed: root.clicked()
    Keys.onSpacePressed: root.clicked()

    background: Rectangle {
        radius: 6
        color: root.selected
               ? (Theme.isDark ? "#263547" : "#EAF3FC")
               : (root.hovered
                  ? (Theme.isDark ? "#2C2E33" : "#F0F4F9")
                  : (Theme.isDark ? "#252526" : "#FFFFFF"))
        border.color: (root.selected || root.hovered) ? Theme.accent : Theme.outline
        border.width: (root.selected || root.hovered) ? 2 : 1
        Behavior on border.color { ColorAnimation { duration: 120 } }
        Behavior on color { ColorAnimation { duration: 120 } }
    }

    contentItem: Item {
        readonly property int footerHeight: root.subtitle.length > 0 ? 34 : 26

        Image {
            id: chemImg
            visible: root.imgKey.length > 0
            anchors {
                top: parent.top
                left: parent.left
                right: parent.right
                bottom: labelCol.top
                topMargin: 4
                leftMargin: 6
                rightMargin: 6
                bottomMargin: 2
            }
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            cache: true
            smooth: true
            mipmap: true
            sourceSize: Qt.size(Math.max(180, Math.round(width * 2)),
                                Math.max(120, Math.round(height * 2)))
            source: root.imgKey.length > 0
                    ? ("image://chem/" + root.imgKey + "?dark=" + (Theme.isDark ? "1" : "0"))
                    : ""
        }

        Canvas {
            id: thumbCanvas
            visible: root.imgKey.length === 0
            anchors {
                top: parent.top
                left: parent.left
                right: parent.right
                bottom: labelCol.top
                margins: 6
            }
            onPaint: ThumbnailPainter.paint(getContext("2d"), width, height, root.thumbData, Theme.textPrimary.toString())
            Component.onCompleted: if (visible) requestPaint()
            Connections {
                target: root
                function onThumbDataChanged() { if (thumbCanvas.visible) thumbCanvas.requestPaint() }
            }
            Connections {
                target: Theme
                function onIsDarkChanged() { if (thumbCanvas.visible) thumbCanvas.requestPaint() }
            }
        }

        Column {
            id: labelCol
            anchors {
                left: parent.left
                right: parent.right
                bottom: parent.bottom
                leftMargin: 5
                rightMargin: 5
                bottomMargin: 4
            }
            height: parent.footerHeight
            spacing: 1

            Text {
                width: parent.width
                text: root.label
                textFormat: Text.PlainText
                color: Theme.textPrimary
                font.family: Theme.fontFamily
                font.pixelSize: 11
                font.weight: root.selected ? Font.DemiBold : Font.Normal
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.Wrap
                maximumLineCount: root.subtitle.length > 0 ? 1 : 2
                elide: Text.ElideRight
            }

            Text {
                visible: root.subtitle.length > 0
                width: parent.width
                text: root.subtitle
                textFormat: Text.PlainText
                color: Theme.textSecondary
                font.family: Theme.fontFamily
                font.pixelSize: 9
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
            }
        }

        Rectangle {
            visible: root.deletable && (root.hovered || delArea.containsMouse)
            width: 18
            height: 18
            radius: 9
            color: delArea.containsMouse ? Theme.error : (Theme.isDark ? "#3C3C3C" : "#E0E0E0")
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: 4

            Text {
                anchors.centerIn: parent
                text: Theme.icon(0xE8BB, 0xF0156)
                color: delArea.containsMouse ? "#FFFFFF" : Theme.textPrimary
                font { family: Theme.fontIcons; pixelSize: 9 }
            }

            MouseArea {
                id: delArea
                anchors.fill: parent
                hoverEnabled: true
                onClicked: (mouse) => {
                    mouse.accepted = true
                    root.deleteRequested()
                }
            }
        }
    }

    FocusRing {
        anchors.fill: parent
        visible: root.activeFocus
        radius: 6
    }
}
