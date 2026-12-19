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

            Card {
                Layout.fillWidth: true
                padding: 18

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 14

                    Rectangle {
                        width: 60
                        height: 60
                        radius: 14
                        color: Theme.accent
                        border.width: 1
                        border.color: Theme.stroke

                        Row {
                            anchors.centerIn: parent
                            spacing: 4
                            Repeater {
                                model: [12, 22, 34, 22, 14]
                                Rectangle {
                                    width: 4
                                    height: modelData
                                    radius: 2
                                    color: "#FFFFFF"
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Text {
                            Layout.fillWidth: true
                            text: "Fmod Bank Tools"
                            color: Theme.ink
                            font.pixelSize: 20
                            font.weight: Font.Bold
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("版本 0.0.1")
                            color: Theme.inkSoft
                            font.pixelSize: 13
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("基于 Wouldubeinta/Fmod-Bank-Tools 的 iOS 版")
                            color: Theme.inkFaint
                            font.pixelSize: 12
                        }
                    }
                }
            }

            NoticeCard {
                Layout.fillWidth: true
                symbol: "✓"
                accent: Theme.green
                title: qsTr("支持的功能")
                text: qsTr("• 提取 .bank 为 .wav（标准 44 字节头 PCM16，自动转换 FMOD 解码的 float/高位深样本）\n• 用替换后的 wav 重建 .bank（iOS 内置编码器输出 PCM16 FSB5）\n• 加密 bank：读取同名 <Bank>.txt 或全局 password.txt 解密；重建时按规则再加密\n• 从「文件」App 导入 bank / wav / 密码 txt，并导出重建产物\n• 勾选/全选删除已导入的 Bank（同时删除本地 Documents/bank 文件）")
            }

            NoticeCard {
                Layout.fillWidth: true
                symbol: "!"
                accent: Theme.red
                title: qsTr("不支持的桌面能力（iOS 平台限制）")
                text: qsTr("• 密码查找（fsbext + Cheat Engine）：Cheat Engine 无 iOS 版，且沙盒禁止读取其他进程内存。请手动输入密码或导入密码 txt。\n• 桌面版 config.ini 自定义目录：固定使用应用沙盒 Documents。\n• 批处理/命令行调用：不提供。")
            }

            Card {
                Layout.fillWidth: true
                spacing: 10

                Text {
                    Layout.fillWidth: true
                    text: qsTr("数据目录（应用沙盒）")
                    color: Theme.ink
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }
                Card {
                    Layout.fillWidth: true
                    padding: 12
                    fill: Theme.rowHover

                    Text {
                        Layout.fillWidth: true
                        text: backend.dataDir
                        color: Theme.inkSoft
                        font.family: Theme.mono
                        font.pixelSize: 12
                        wrapMode: Text.WrapAnywhere
                    }
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("已开启 UIFileSharingEnabled：可在「文件」App → 我的 iPhone → Fmod Bank Tools 中查看 bank / wav / build / fsb，并直接拷入或拷出文件。")
                    color: Theme.inkSoft
                    font.pixelSize: 13
                    lineHeight: 1.3
                    wrapMode: Text.Wrap
                }
            }

            Card {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: qsTr("许可与致谢")
                    color: Theme.ink
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("原项目基于 MIT 许可；FMOD Engine 及其 FSBank 库的使用受 Firelight Technologies 许可约束（详见 FMOD_LICENSE.TXT）。本 App 仅调用 FMOD iOS SDK 静态库，不包含任何绕过许可的修改。")
                    color: Theme.inkSoft
                    font.pixelSize: 13
                    lineHeight: 1.35
                    wrapMode: Text.Wrap
                }
            }
        }
    }
}
