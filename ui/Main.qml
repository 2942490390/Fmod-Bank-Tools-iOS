import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: window
    visible: true
    width: 393
    height: 852
    title: qsTr("Fmod Bank Tools")
    color: Theme.bg

    // 安全区尺寸（来自 UIKit safeAreaInsets）
    readonly property real safeTop: Math.max(backend.safeTop, 12)
    readonly property real safeBottom: backend.safeBottom
    readonly property int tabBarHeight: Theme.tabBarHeight

    property int currentPage: 0

    function syncTheme() {
        Theme.dark = backend.darkMode;
    }

    onWidthChanged: backend.refreshSafeArea()
    onHeightChanged: backend.refreshSafeArea()
    Component.onCompleted: {
        backend.refreshSafeArea();
        backend.refreshTheme();
        syncTheme();
    }

    Connections {
        target: backend
        function onThemeChanged() { window.syncTheme() }
    }

    // 页面背景
    Rectangle {
        anchors.fill: parent
        color: Theme.bg
    }

    // 任务进度条：任务进行时显示
    Rectangle {
        visible: backend.busy
        x: 0
        y: window.safeTop
        width: window.width * Math.max(0, Math.min(1, backend.progress / 100))
        height: 2
        color: Theme.accent
        z: 20
    }

    // 页面区域：位于状态栏下方与底部标签栏之间
    StackLayout {
        id: pageStack
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: window.safeTop + 4
        anchors.bottom: tabBar.top
        clip: true
        currentIndex: window.currentPage

        ExtractPage {}
        RebuildPage {}
        PasswordPage {}
        AboutPage {}
    }

    // 底部标签栏：贴底显示，高度包含底部安全区
    Rectangle {
        id: tabBar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: window.tabBarHeight + window.safeBottom
        color: Theme.surface
        z: 10

        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 1
            color: Theme.divider
        }

        Row {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: window.tabBarHeight

            Repeater {
                model: [
                    { title: qsTr("提取"), kind: "extract" },
                    { title: qsTr("重建"), kind: "rebuild" },
                    { title: qsTr("密码"), kind: "password" },
                    { title: qsTr("关于"), kind: "about" }
                ]
                TabItem {
                    width: parent.width / 4
                    height: parent.height
                    title: modelData.title
                    kind: modelData.kind
                    selected: window.currentPage === index
                    onClicked: window.currentPage = index
                }
            }
        }
    }
}
