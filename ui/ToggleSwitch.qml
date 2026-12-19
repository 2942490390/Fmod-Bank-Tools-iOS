import QtQuick
import QtQuick.Controls

// 开关控件：点击切换选中状态。
Item {
    id: root

    property bool checked: false
    signal switched(bool value)

    implicitWidth: 50
    implicitHeight: 30
    opacity: enabled ? 1.0 : 0.45

    Rectangle {
        id: track
        anchors.fill: parent
        radius: height / 2
        color: root.checked ? Theme.green : Theme.switchOff
        antialiasing: true
        Behavior on color { ColorAnimation { duration: 140 } }

        Rectangle {
            id: thumb
            width: 26
            height: 26
            radius: 13
            y: 2
            x: root.checked ? root.width - width - 2 : 2
            color: Theme.switchThumb
            antialiasing: true
            Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
        }
    }

    MouseArea {
        anchors.fill: parent
        enabled: root.enabled
        onClicked: root.switched(!root.checked)
    }
}
