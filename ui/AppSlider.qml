import QtQuick
import QtQuick.Controls

// 滑块控件
Slider {
    id: root

    implicitHeight: 40
    leftPadding: 2
    rightPadding: 2
    topPadding: 0
    bottomPadding: 0
    focusPolicy: Qt.NoFocus

    background: Rectangle {
        x: root.leftPadding
        y: root.topPadding + (root.availableHeight - height) / 2
        width: root.availableWidth
        height: 6
        radius: 3
        color: Theme.sliderTrack

        Rectangle {
            width: Math.max(0, Math.min(parent.width, root.visualPosition * parent.width))
            height: parent.height
            radius: 3
            color: Theme.accent
        }
    }

    handle: Rectangle {
        x: root.leftPadding + root.visualPosition * (root.availableWidth - width)
        y: root.topPadding + (root.availableHeight - height) / 2
        width: 24
        height: 24
        radius: 12
        color: Theme.switchThumb
        border.width: 1
        border.color: Theme.strokeStrong
    }
}
