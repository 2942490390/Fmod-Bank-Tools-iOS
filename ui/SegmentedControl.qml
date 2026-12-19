import QtQuick
import QtQuick.Layouts

// 分段选择控件。
Rectangle {
    id: root

    property var model: []
    property int currentIndex: 0
    signal activated(int index)

    implicitHeight: 40
    Layout.fillWidth: true
    radius: 10
    color: Theme.segmentTrack
    border.width: 1
    border.color: Theme.stroke
    antialiasing: true

    readonly property real segWidth: (width - 6) / Math.max(1, root.model.length)

    Rectangle {
        id: indicator
        x: 3 + root.currentIndex * root.segWidth
        y: 3
        width: root.segWidth
        height: root.height - 6
        radius: 8
        color: Theme.segmentIndicator
        border.width: 1
        border.color: Theme.stroke
        antialiasing: true
        Behavior on x { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
    }

    Row {
        anchors.fill: parent
        anchors.margins: 3

        Repeater {
            model: root.model
            Item {
                width: root.segWidth
                height: parent.height

                Text {
                    anchors.centerIn: parent
                    text: modelData
                    color: index === root.currentIndex ? Theme.ink : Theme.inkSoft
                    font.pixelSize: 14
                    font.weight: index === root.currentIndex ? Font.DemiBold : Font.Normal
                }
                MouseArea {
                    anchors.fill: parent
                    enabled: root.enabled
                    onClicked: {
                        root.currentIndex = index;
                        root.activated(index);
                    }
                }
            }
        }
    }
}
