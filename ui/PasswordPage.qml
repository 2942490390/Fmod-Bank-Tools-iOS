import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: page
    contentWidth: availableWidth
    contentHeight: contentBox.height
    clip: true
    ScrollBar.vertical.policy: ScrollBar.AsNeeded

    // 第 0 项为全局密码，其后与 backend.passwordScopes 一一对应
    property var scopeValues: [""].concat(backend.passwordScopes)
    property bool showPassword: false

    Item {
        id: contentBox
        width: page.availableWidth
        height: contentColumn.implicitHeight + 12 + 20 + (Qt.inputMethod.visible ? 280 : 0)

        ColumnLayout {
            id: contentColumn
            width: Math.min(parent.width - 32, Theme.pageMaxWidth)
            x: (parent.width - width) / 2
            y: 10
            spacing: 12

            NoticeCard {
                Layout.fillWidth: true
                symbol: "!"
                accent: Theme.red
                title: qsTr("iOS 不支持密码查找")
                text: backend.platformNotice
            }

            NoticeCard {
                Layout.fillWidth: true
                symbol: "i"
                accent: Theme.accent
                title: qsTr("手动输入 / 导入密码文件")
                text: qsTr("选择作用范围 → 输入密码（或点“从 .txt 导入密码”读取文件内容）→ 保存。\n同名 <Bank>.txt 优先于全局 password.txt；重建时若存在对应密码文件，产物会用同一密码重新加密。")
            }

            Card {
                Layout.fillWidth: true
                spacing: 12

                Text {
                    Layout.fillWidth: true
                    text: qsTr("作用范围")
                    color: Theme.ink
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }

                DropdownSelect {
                    id: scopeBox
                    Layout.fillWidth: true
                    enabled: !backend.busy
                    model: {
                        var out = [qsTr("全局 · password.txt")];
                        var scopes = backend.passwordScopes;
                        for (var i = 0; i < scopes.length; i++)
                            out.push(qsTr("仅 %1.txt").arg(scopes[i]));
                        return out;
                    }
                    onActivated: function(index) {
                        backend.readPassword(page.scopeValues[index]);
                    }
                }
            }

            Card {
                Layout.fillWidth: true
                spacing: 12

                Text {
                    Layout.fillWidth: true
                    text: qsTr("密码")
                    color: Theme.ink
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }

                AppTextField {
                    id: pwdField
                    Layout.fillWidth: true
                    enabled: !backend.busy
                    placeholderText: qsTr("在此输入密码")
                    echoMode: page.showPassword ? TextInput.Normal : TextInput.Password
                    onTextEdited: backend.passwordDraft = text
                }

                SettingRow {
                    text: qsTr("显示密码")
                    checked: page.showPassword
                    enabled: !backend.busy
                    onSwitched: function(value) { page.showPassword = value }
                }

                AppButton {
                    Layout.fillWidth: true
                    text: qsTr("保存密码")
                    symbol: "✓"
                    primary: true
                    enabled: !backend.busy
                    onClicked: backend.applyPassword(page.scopeValues[scopeBox.currentIndex], pwdField.text)
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    AppButton {
                        Layout.fillWidth: true
                        compact: true
                        implicitHeight: 42
                        text: qsTr("从 .txt 导入密码")
                        symbol: "⇧"
                        enabled: !backend.busy
                        onClicked: backend.pickPasswordFile()
                    }
                    AppButton {
                        Layout.fillWidth: true
                        compact: true
                        implicitHeight: 42
                        text: qsTr("清除")
                        destructive: true
                        enabled: !backend.busy
                        onClicked: backend.clearPassword(page.scopeValues[scopeBox.currentIndex])
                    }
                }
            }

            Card {
                Layout.fillWidth: true

                Text {
                    Layout.fillWidth: true
                    text: qsTr("已有密码文件（Documents/bank）")
                    color: Theme.ink
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }

                Text {
                    Layout.fillWidth: true
                    visible: backend.passwordFiles.length === 0
                    text: qsTr("（无）")
                    color: Theme.inkFaint
                    font.pixelSize: 14
                }

                Repeater {
                    model: backend.passwordFiles
                    delegate: FileRow {
                        Layout.fillWidth: true
                        badge: "T"
                        text: modelData
                    }
                }
            }
        }
    }

    Connections {
        target: backend
        function onPasswordDraftChanged() {
            if (!pwdField.activeFocus && pwdField.text !== backend.passwordDraft)
                pwdField.text = backend.passwordDraft;
        }
    }

    Component.onCompleted: pwdField.text = backend.passwordDraft
}
