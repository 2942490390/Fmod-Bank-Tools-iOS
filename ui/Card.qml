import QtQuick
import QtQuick.Layouts

// 卡片容器：表面填充 + 1px 描边，子项放入内部 ColumnLayout。
Rectangle {
    id: root

    property int padding: 16
    property color fill: Theme.surface
    property alias spacing: body.spacing
    default property alias content: body.data

    implicitHeight: body.implicitHeight + padding * 2
    color: root.fill
    radius: Theme.cardRadius
    border.width: 1
    border.color: Theme.stroke
    antialiasing: true

    ColumnLayout {
        id: body
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: root.padding
        spacing: 12
    }
}
