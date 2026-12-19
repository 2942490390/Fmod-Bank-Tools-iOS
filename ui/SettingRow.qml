import QtQuick
import QtQuick.Layouts

// 设置行：左侧标题/说明 + 右侧开关
RowLayout {
    id: root

    property string text: ""
    property string detail: ""
    property bool checked: false
    signal switched(bool value)

    Layout.fillWidth: true
    spacing: 12

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 2

        Text {
            Layout.fillWidth: true
            text: root.text
            color: root.enabled ? Theme.ink : Theme.inkFaint
            font.pixelSize: 15
            wrapMode: Text.Wrap
        }
        Text {
            Layout.fillWidth: true
            visible: root.detail !== ""
            text: root.detail
            color: Theme.inkFaint
            font.pixelSize: 13
            wrapMode: Text.Wrap
        }
    }

    ToggleSwitch {
        Layout.alignment: Qt.AlignVCenter
        checked: root.checked
        enabled: root.enabled
        onSwitched: function(value) { root.switched(value) }
    }
}
