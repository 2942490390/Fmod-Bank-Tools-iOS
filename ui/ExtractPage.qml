import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: page
    contentWidth: availableWidth
    contentHeight: contentBox.height
    clip: true
    ScrollBar.vertical.policy: ScrollBar.AsNeeded

    // 已勾选的 Bank：{ "文件名.bank": true }
    property var selected: ({})
    readonly property int selectedCount: Object.keys(selected).length

    function isSelected(name) {
        return page.selected[name] === true;
    }
    function toggleBank(name) {
        var next = Object.assign({}, page.selected);
        if (next[name])
            delete next[name];
        else
            next[name] = true;
        page.selected = next;
    }
    function selectAll() {
        var next = {};
        for (var i = 0; i < backend.bankFiles.length; ++i)
            next[backend.bankFiles[i]] = true;
        page.selected = next;
    }
    function clearSelection() {
        page.selected = {};
    }
    function pruneSelection() {
        var next = {};
        for (var i = 0; i < backend.bankFiles.length; ++i) {
            var name = backend.bankFiles[i];
            if (page.selected[name] === true)
                next[name] = true;
        }
        page.selected = next;
    }
    function deleteSelected() {
        var names = Object.keys(page.selected);
        backend.removeBankFiles(names);
        confirmDelete.close();
        page.pruneSelection();
    }

    Connections {
        target: backend
        function onFilesChanged() { page.pruneSelection(); }
    }

    Item {
        id: contentBox
        width: page.availableWidth
        height: contentColumn.implicitHeight + 12 + 20

        ColumnLayout {
            id: contentColumn
            width: Math.min(parent.width - 32, Theme.pageMaxWidth)
            x: (parent.width - width) / 2
            y: 10
            spacing: 12

            NoticeCard {
                Layout.fillWidth: true
                symbol: "1"
                accent: Theme.accent
                title: qsTr("导入 .bank")
                text: qsTr("从「文件」App 选择 .bank 文件导入沙盒（Documents/bank）。加密 bank 还需在「密码」页设置密码（同名 <Bank>.txt 优先于全局 password.txt）。")
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                AppButton {
                    Layout.fillWidth: true
                    text: qsTr("从文件导入 .bank")
                    symbol: "＋"
                    primary: true
                    enabled: !backend.busy
                    onClicked: backend.importBanks()
                }
                AppButton {
                    text: qsTr("刷新")
                    implicitWidth: 80
                    enabled: !backend.busy
                    onClicked: backend.refresh()
                }
            }

            // 已导入的 Bank 列表
            Card {
                Layout.fillWidth: true

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Text {
                        text: qsTr("已导入的 Bank")
                        color: Theme.ink
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                        Layout.fillWidth: true
                    }
                    Rectangle {
                        width: countText.implicitWidth + 14
                        height: 22
                        radius: 11
                        color: Theme.accentSoft
                        Text {
                            id: countText
                            anchors.centerIn: parent
                            text: backend.bankFiles.length
                            color: Theme.accent
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    visible: backend.bankFiles.length === 0
                    text: qsTr("尚未导入任何 .bank 文件")
                    color: Theme.inkFaint
                    font.pixelSize: 14
                }

                Repeater {
                    model: backend.bankFiles
                    delegate: FileRow {
                        Layout.fillWidth: true
                        selectable: true
                        badge: "B"
                        text: modelData
                        checked: page.isSelected(modelData)
                        onToggled: page.toggleBank(modelData)
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    visible: backend.bankFiles.length > 0

                    AppButton {
                        Layout.fillWidth: true
                        compact: true
                        text: page.selectedCount === backend.bankFiles.length && backend.bankFiles.length > 0
                              ? qsTr("取消全选") : qsTr("全选")
                        enabled: !backend.busy
                        onClicked: {
                            if (page.selectedCount === backend.bankFiles.length)
                                page.clearSelection();
                            else
                                page.selectAll();
                        }
                    }
                    AppButton {
                        Layout.fillWidth: true
                        compact: true
                        destructive: true
                        text: qsTr("删除所选 (%1)").arg(page.selectedCount)
                        enabled: !backend.busy && page.selectedCount > 0
                        onClicked: confirmDelete.open()
                    }
                }
            }

            AppButton {
                Layout.fillWidth: true
                implicitHeight: 50
                text: backend.busy ? qsTr("处理中…") : qsTr("开始提取")
                symbol: backend.busy ? "◌" : "▶"
                primary: true
                enabled: !backend.busy && backend.bankFiles.length > 0
                onClicked: backend.startExtract()
            }

            NoticeCard {
                Layout.fillWidth: true
                symbol: "✓"
                accent: Theme.green
                title: qsTr("提取产物")
                text: qsTr("标准 44 字节头 PCM16 WAV（解码后的 float/高位深样本自动转换）与 wav 列表 <Bank>[n].txt 位于 Documents/wav/<Bank>[n]/。可在「文件」App 中查看，或切到「重建」页替换 wav 后重建。主 bank（Master.bank / Master.strings.bank）不含音频，可忽略。")
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: qsTr("运行日志")
                    color: Theme.ink
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }
                AppButton {
                    compact: true
                    text: qsTr("清空")
                    implicitHeight: 34
                    enabled: !backend.busy && backend.logText.length > 0
                    onClicked: backend.clearLog()
                }
            }

            LogPanel {
                Layout.fillWidth: true
                panelHeight: 220
                logText: backend.logText
            }
        }
    }

    // 批量操作确认弹窗
    Popup {
        id: confirmDelete
        parent: page
        modal: true
        focus: true
        anchors.centerIn: Overlay.overlay
        width: Math.min(page.width - 48, 320)
        padding: 20
        closePolicy: Popup.CloseOnEscape

        background: Rectangle {
            color: Theme.surface
            radius: Theme.cardRadius
            border.width: 1
            border.color: Theme.stroke
        }

        contentItem: ColumnLayout {
            spacing: 14

            Text {
                Layout.fillWidth: true
                text: qsTr("删除已选 Bank？")
                color: Theme.ink
                font.pixelSize: 17
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
            }
            Text {
                Layout.fillWidth: true
                text: qsTr("将从本地 Documents/bank 永久删除所选的 %1 个 .bank 文件（同时从已导入列表移除），删除后无法恢复。").arg(page.selectedCount)
                color: Theme.inkSoft
                font.pixelSize: 14
                lineHeight: 1.35
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                AppButton {
                    Layout.fillWidth: true
                    compact: true
                    implicitHeight: 42
                    text: qsTr("取消")
                    onClicked: confirmDelete.close()
                }
                AppButton {
                    Layout.fillWidth: true
                    compact: true
                    implicitHeight: 42
                    destructive: true
                    text: qsTr("删除")
                    onClicked: page.deleteSelected()
                }
            }
        }
    }
}
