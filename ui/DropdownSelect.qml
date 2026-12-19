import QtQuick
import QtQuick.Controls

// 下拉选择器：点击展开选项列表。
Item {
    id: root

    property var model: []
    property int currentIndex: 0
    property string placeholder: ""
    signal activated(int index)

    readonly property bool hasSelection: model && model.length > 0 && currentIndex >= 0 && currentIndex < model.length

    implicitHeight: 48
    implicitWidth: 200
    opacity: enabled ? 1.0 : 0.5

    Rectangle {
        anchors.fill: parent
        radius: Theme.controlRadius
        color: Theme.field
        border.width: 1
        border.color: Theme.stroke
        antialiasing: true
    }

    Text {
        anchors.left: parent.left
        anchors.leftMargin: 14
        anchors.right: chevron.left
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        text: root.hasSelection ? root.model[root.currentIndex] : root.placeholder
        color: root.hasSelection ? Theme.ink : Theme.inkFaint
        font.pixelSize: 15
        elide: Text.ElideRight
    }

    Text {
        id: chevron
        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        text: "▾"
        color: Theme.inkSoft
        font.pixelSize: 16
    }

    MouseArea {
        anchors.fill: parent
        enabled: root.enabled && root.model && root.model.length > 0
        onClicked: {
            var topInWindow = root.mapToItem(null, 0, 0).y;
            var popupHeight = Math.min(280, root.model.length * 44 + 12);
            var below = topInWindow + root.height + 8 + popupHeight < root.Window.window.height - 12;
            popup.y = below ? root.height + 6 : -(popupHeight + 6);
            popup.open();
        }
    }

    Popup {
        id: popup
        parent: root
        width: root.width
        padding: 6
        modal: false
        closePolicy: Popup.CloseOnPressOutsideParent | Popup.CloseOnEscape

        background: Rectangle {
            radius: 12
            color: Theme.popup
            border.width: 1
            border.color: Theme.stroke
            antialiasing: true
        }

        contentItem: Column {
            spacing: 2

            Repeater {
                model: root.model
                Rectangle {
                    width: root.width - 12
                    height: 42
                    radius: 8
                    color: index === root.currentIndex
                           ? Theme.accentSoft
                           : (rowMouse.containsMouse ? Theme.rowHover : "transparent")

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 12
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData
                        color: index === root.currentIndex ? Theme.accent : Theme.ink
                        font.pixelSize: 15
                        font.weight: index === root.currentIndex ? Font.DemiBold : Font.Normal
                        elide: Text.ElideRight
                    }
                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            root.currentIndex = index;
                            root.activated(index);
                            popup.close();
                        }
                    }
                }
            }
        }
    }
}
