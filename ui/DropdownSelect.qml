import QtQuick
import QtQuick.Controls

// 下拉选择器：点击展开可滚动的选项列表。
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
            var rowHeight = 44;
            var maxHeight = 280;
            var popupHeight = Math.min(maxHeight, root.model.length * rowHeight + 12);
            popup.height = popupHeight;
            var win = root.Window.window;
            var windowHeight = win ? win.height : Overlay.overlay.height;
            var sceneY = root.mapToItem(null, 0, 0).y;
            var below = sceneY + root.height + 6 + popupHeight <= windowHeight - 8;
            var above = sceneY - popupHeight - 6 >= 8;
            popup.y = (below || !above) ? root.height + 6 : -(popupHeight + 6);
            listView.contentY = 0;
            popup.open();
        }
    }

    Popup {
        id: popup
        parent: root
        x: 0
        width: root.width
        padding: 6
        modal: false
        closePolicy: Popup.CloseOnPressOutside | Popup.CloseOnEscape

        background: Rectangle {
            radius: 12
            color: Theme.popup
            border.width: 1
            border.color: Theme.stroke
            antialiasing: true
        }

        contentItem: ListView {
            id: listView
            clip: true
            model: root.model
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            ScrollBar.vertical: ScrollBar {
                policy: ScrollBar.AsNeeded
            }

            delegate: Rectangle {
                width: listView.width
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
