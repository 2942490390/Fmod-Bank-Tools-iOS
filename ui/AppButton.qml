import QtQuick
import QtQuick.Controls

// 胶囊按钮：primary 为主操作样式，destructive 为危险操作样式。
Button {
    id: root

    property bool primary: false
    property bool destructive: false
    property bool compact: false
    property string symbol: ""

    implicitHeight: compact ? 38 : 48
    implicitWidth: contentRow.implicitWidth + (compact ? 24 : 32)
    leftPadding: 0
    rightPadding: 0
    topPadding: 0
    bottomPadding: 0
    focusPolicy: Qt.NoFocus
    font.pixelSize: compact ? 14 : 15
    font.weight: Font.DemiBold
    opacity: enabled ? 1.0 : 0.45

    readonly property color labelColor: primary ? Theme.accentInk : (destructive ? Theme.red : Theme.ink)

    background: Rectangle {
        radius: Theme.controlRadius
        color: {
            if (root.primary)
                return root.down ? Theme.accentDeep : Theme.accent;
            if (root.destructive)
                return Theme.redSoft;
            return root.down ? Theme.surfacePressed : Theme.surfaceSecondary;
        }
        border.width: root.primary ? 0 : 1
        border.color: root.destructive ? Qt.rgba(Theme.red.r, Theme.red.g, Theme.red.b, 0.28) : Theme.stroke
        antialiasing: true
    }

    contentItem: Item {
        Row {
            id: contentRow
            anchors.centerIn: parent
            spacing: 6

            Text {
                visible: root.symbol !== ""
                anchors.verticalCenter: parent.verticalCenter
                text: root.symbol
                color: root.labelColor
                font.pixelSize: root.font.pixelSize + 1
                font.weight: Font.DemiBold
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: root.text
                color: root.labelColor
                font: root.font
                elide: Text.ElideRight
            }
        }
    }
}
