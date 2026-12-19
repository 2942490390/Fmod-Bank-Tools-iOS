import QtQuick
import QtQuick.Layouts

// 提示卡片：左侧图标、标题与正文说明。
Card {
    id: root

    property string title: ""
    property string text: ""
    property color accent: Theme.accent
    property string symbol: "i"

    fill: Theme.surface
    spacing: 10

    function tinted(c, a) {
        return Qt.rgba(c.r, c.g, c.b, Theme.dark ? a * 1.6 : a);
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 10

        Rectangle {
            width: 28
            height: 28
            radius: 14
            color: root.tinted(root.accent, 0.14)
            Text {
                anchors.centerIn: parent
                text: root.symbol
                color: root.accent
                font.pixelSize: 14
                font.weight: Font.Bold
            }
        }

        Text {
            Layout.fillWidth: true
            text: root.title
            color: Theme.ink
            font.pixelSize: 16
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
        }
    }

    Text {
        Layout.fillWidth: true
        text: root.text
        color: Theme.inkSoft
        font.pixelSize: 14
        lineHeight: 1.35
        wrapMode: Text.Wrap
    }
}
