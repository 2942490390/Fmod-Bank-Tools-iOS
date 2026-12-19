import QtQuick

// 标签栏选项：显示图标与标题，选中时使用强调色。
Item {
    id: root

    property string title: ""
    property string kind: "extract"
    property bool selected: false
    signal clicked()

    Column {
        anchors.centerIn: parent
        spacing: 3

        TabIcon {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 24
            height: 24
            kind: root.kind
            color: root.selected ? Theme.accent : Theme.inkFaint
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: root.title
            color: root.selected ? Theme.accent : Theme.inkFaint
            font.pixelSize: 11
            font.weight: root.selected ? Font.DemiBold : Font.Normal
        }
    }

    MouseArea {
        anchors.fill: parent
        onClicked: root.clicked()
    }
}
