import QtQuick
import QtQuick.Controls

// 日志面板：只读文本显示区域。
Rectangle {
    id: root

    property string logText: ""
    property int panelHeight: 220

    implicitHeight: panelHeight
    radius: Theme.controlRadius
    color: Theme.logBg
    border.width: 1
    border.color: Theme.stroke
    antialiasing: true

    ScrollView {
        id: scroll
        anchors.fill: parent
        anchors.margins: 12
        clip: true
        background: null
        ScrollBar.vertical.policy: ScrollBar.AsNeeded

        TextArea {
            id: area
            width: scroll.availableWidth
            readOnly: true
            selectByMouse: true
            text: root.logText
            placeholderText: qsTr("暂无日志")
            placeholderTextColor: Theme.logPlaceholder
            wrapMode: Text.WrapAnywhere
            color: Theme.logText
            selectionColor: Theme.accent
            selectedTextColor: Theme.accentInk
            font.family: Theme.mono
            font.pixelSize: 12
            background: null
            padding: 0
        }
    }
}
