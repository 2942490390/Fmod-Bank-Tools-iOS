import QtQuick
import QtQuick.Controls

// 文本输入框
TextField {
    id: root

    implicitHeight: 48
    leftPadding: 14
    rightPadding: 14
    topPadding: 0
    bottomPadding: 0
    color: Theme.ink
    placeholderTextColor: Theme.inkFaint
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentInk
    font.pixelSize: 16
    verticalAlignment: TextInput.AlignVCenter
    selectByMouse: true

    background: Rectangle {
        radius: Theme.controlRadius
        color: Theme.field
        border.width: 1
        border.color: root.activeFocus ? Theme.accent : Theme.stroke
        antialiasing: true
    }
}
