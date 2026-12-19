import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: page
    contentWidth: availableWidth
    contentHeight: contentBox.height
    clip: true
    ScrollBar.vertical.policy: ScrollBar.AsNeeded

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
                symbol: "2"
                accent: Theme.indigo
                title: qsTr("替换 wav 并重建 .bank")
                text: qsTr("先完成提取。可在「文件」App → 我的 iPhone → Fmod Bank Tools → wav 中直接替换 wav，或用下方按钮导入同名 wav 覆盖到指定分组。\n替换的 wav 格式/采样率需与原文件一致，且时长不能超过原音频。")
            }

            Card {
                Layout.fillWidth: true
                spacing: 12

                Text {
                    Layout.fillWidth: true
                    text: qsTr("WAV 分组（<Bank>[n]）")
                    color: Theme.ink
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }

                DropdownSelect {
                    id: groupBox
                    Layout.fillWidth: true
                    model: backend.wavGroups
                    placeholder: qsTr("（暂无分组，请先提取）")
                    enabled: !backend.busy && backend.wavGroups.length > 0
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    AppButton {
                        Layout.fillWidth: true
                        compact: true
                        implicitHeight: 42
                        text: qsTr("导入 .wav")
                        symbol: "↑"
                        enabled: !backend.busy && groupBox.hasSelection
                        onClicked: backend.importWavs(groupBox.model[groupBox.currentIndex])
                    }
                    AppButton {
                        Layout.fillWidth: true
                        compact: true
                        implicitHeight: 42
                        text: qsTr("导出分组")
                        symbol: "⇣"
                        enabled: !backend.busy && groupBox.hasSelection
                        onClicked: backend.exportWavGroup(groupBox.model[groupBox.currentIndex])
                    }
                }
            }

            Card {
                Layout.fillWidth: true
                spacing: 12

                Text {
                    Layout.fillWidth: true
                    text: qsTr("重建选项")
                    color: Theme.ink
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("编码格式")
                    color: Theme.inkSoft
                    font.pixelSize: 13
                }

                SegmentedControl {
                    model: ["Vorbis", "PCM", "FADPCM"]
                    currentIndex: backend.format === "pcm" ? 1 : (backend.format === "fadpcm" ? 2 : 0)
                    onActivated: function(index) {
                        backend.format = ["vorbis", "pcm", "fadpcm"][index];
                    }
                }

                // iOS 内置 FSBank 兼容层说明
                Card {
                    Layout.fillWidth: true
                    visible: backend.builtinEncoder
                    padding: 12
                    fill: Theme.surfaceSecondary

                    Text {
                        Layout.fillWidth: true
                        text: qsTr("提示：iOS 无官方 FSBank 库，无论选择哪种格式，均输出未压缩 PCM16 FSB5（含同名密码再加密），体积会更大但 FMOD 可正常加载。")
                        color: Theme.inkSoft
                        font.pixelSize: 13
                        lineHeight: 1.3
                        wrapMode: Text.Wrap
                    }
                }

                // 质量设置
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("质量")
                        color: Theme.ink
                        font.pixelSize: 15
                    }
                    Rectangle {
                        width: qualityText.implicitWidth + 14
                        height: 24
                        radius: 12
                        color: Theme.accentSoft
                        Text {
                            id: qualityText
                            anchors.centerIn: parent
                            text: backend.quality + "%"
                            color: Theme.accent
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                    }
                }

                AppSlider {
                    Layout.fillWidth: true
                    from: 1
                    to: 100
                    stepSize: 1
                    enabled: !backend.busy
                    value: backend.quality
                    onMoved: backend.quality = Math.round(value)
                }

                // 线程设置
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("编码线程")
                        color: Theme.ink
                        font.pixelSize: 15
                    }
                    Rectangle {
                        width: threadText.implicitWidth + 14
                        height: 24
                        radius: 12
                        color: Theme.accentSoft
                        Text {
                            id: threadText
                            anchors.centerIn: parent
                            text: backend.threads
                            color: Theme.indigo
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                    }
                }

                AppSlider {
                    Layout.fillWidth: true
                    from: 1
                    to: backend.maxThreads
                    stepSize: 1
                    enabled: !backend.busy
                    value: backend.threads
                    onMoved: backend.threads = Math.round(value)
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: Theme.divider
                }

                SettingRow {
                    text: qsTr("使用 FSBank 默认设置")
                    checked: backend.defaultSettings
                    enabled: !backend.busy
                    onSwitched: function(value) { backend.defaultSettings = value }
                }

                SettingRow {
                    text: qsTr("写入 SyncPoint")
                    detail: qsTr("在音频循环点写入同步标记")
                    checked: backend.encodeSyncPoint
                    enabled: !backend.defaultSettings && !backend.busy
                    onSwitched: function(value) { backend.encodeSyncPoint = value }
                }

                SettingRow {
                    text: qsTr("循环标记")
                    detail: qsTr("标记为循环播放")
                    checked: backend.looping
                    enabled: !backend.defaultSettings && !backend.busy
                    onSwitched: function(value) { backend.looping = value }
                }

                SettingRow {
                    text: qsTr("内嵌文件名")
                    detail: qsTr("把 wav 文件名写入 FSB 名称表")
                    checked: backend.embededFileNames
                    enabled: !backend.defaultSettings && !backend.busy
                    onSwitched: function(value) { backend.embededFileNames = value }
                }
            }

            AppButton {
                Layout.fillWidth: true
                implicitHeight: 50
                text: backend.busy ? qsTr("处理中…") : qsTr("开始重建")
                symbol: backend.busy ? "◌" : "⟳"
                primary: true
                enabled: !backend.busy && backend.wavGroups.length > 0
                onClicked: backend.startRebuild()
            }

            Card {
                Layout.fillWidth: true

                Text {
                    Layout.fillWidth: true
                    text: qsTr("重建产物（Documents/build）")
                    color: Theme.ink
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }

                Text {
                    Layout.fillWidth: true
                    visible: backend.buildFiles.length === 0
                    text: qsTr("尚未生成 .bank 文件")
                    color: Theme.inkFaint
                    font.pixelSize: 14
                }

                Repeater {
                    model: backend.buildFiles
                    delegate: FileRow {
                        Layout.fillWidth: true
                        badge: "B"
                        text: modelData
                    }
                }

                AppButton {
                    Layout.fillWidth: true
                    text: qsTr("导出重建的 Bank…")
                    symbol: "⇧"
                    enabled: !backend.busy && backend.buildFiles.length > 0
                    onClicked: backend.exportBuild()
                }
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
                panelHeight: 200
                logText: backend.logText
            }
        }
    }
}
