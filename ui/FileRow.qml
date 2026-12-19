import QtQuick
import QtQuick.Layouts

// 列表行；selectable 为 true 时显示复选框并触发 toggled。
Item {
    id: root

    property string text: ""
    property string badge: "B"
    property bool selectable: false
    property bool checked: false
    signal toggled()

    Layout.fillWidth: true
    implicitHeight: 40

    RowLayout {
        anchors.fill: parent
        spacing: 10

        // 复选框
        Rectangle {
            visible: root.selectable
            width: 24
            height: 24
            radius: 7
            color: root.checked ? Theme.accent : "transparent"
            border.width: root.checked ? 0 : 1.5
            border.color: Theme.strokeStrong
            antialiasing: true

            Text {
                anchors.centerIn: parent
                visible: root.checked
                text: "✓"
                color: Theme.accentInk
                font.pixelSize: 15
                font.weight: Font.Bold
            }
        }

        // 文件类型徽标
        Rectangle {
            visible: !root.selectable
            width: 32
            height: 32
            radius: 8
            color: Theme.accentSoft

            Text {
                anchors.centerIn: parent
                text: root.badge
                color: Theme.accent
                font.pixelSize: 13
                font.weight: Font.Bold
            }
        }

        Text {
            Layout.fillWidth: true
            text: root.text
            color: Theme.ink
            font.pixelSize: 15
            elide: Text.ElideMiddle
        }
    }

    MouseArea {
        anchors.fill: parent
        enabled: root.selectable
        onClicked: root.toggled()
    }
}
