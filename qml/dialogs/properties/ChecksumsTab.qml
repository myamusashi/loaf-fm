pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

ColumnLayout {
    id: checksumsTab

    required property Theme appTheme
    required property bool loading
    required property string checksumError
    required property string md5Text
    required property string sha256Text
    required property string compareHash
    required property string trimmedCompareHash
    required property bool checksumMatches

    signal compareHashEdited(string text)
    signal toastRequested(string kind, string text)

    spacing: 8

    Text {
        visible: checksumsTab.loading
        text: qsTr("Calculating MD5 and SHA-256…")
        color: checksumsTab.appTheme.textMuted
        font.pixelSize: checksumsTab.appTheme.fs(12)
        Layout.margins: 8
    }

    Text {
        visible: !checksumsTab.loading && checksumsTab.checksumError.length > 0
        text: checksumsTab.checksumError
        color: checksumsTab.appTheme.danger
        font.pixelSize: checksumsTab.appTheme.fs(12)
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }

    Loaf.ListGroup {
        visible: !checksumsTab.loading && checksumsTab.md5Text.length > 0

        Repeater {
            model: [
                {
                    name: "MD5",
                    value: checksumsTab.md5Text
                },
                {
                    name: "SHA-256",
                    value: checksumsTab.sha256Text
                }
            ]

            delegate: RowLayout {
                id: hashRow
                required property var modelData

                Layout.fillWidth: true
                Layout.margins: 6
                spacing: 8

                InfoRow {
                    appTheme: checksumsTab.appTheme
                    label: hashRow.modelData.name
                    value: hashRow.modelData.value
                    mono: true
                }

                Loaf.Button {
                    icon: "copy"
                    accessibleName: qsTr("Copy %1").arg(hashRow.modelData.name)
                    tooltipText: qsTr("Copy")
                    onClicked: {
                        NativeBridge.setClipboardText(hashRow.modelData.value);
                        checksumsTab.toastRequested("info", qsTr("%1 copied").arg(hashRow.modelData.name));
                    }
                }
            }
        }
    }

    Text {
        text: qsTr("Verify")
        visible: !checksumsTab.loading && checksumsTab.md5Text.length > 0
        color: checksumsTab.appTheme.primary
        font.pixelSize: checksumsTab.appTheme.fs(12)
        font.bold: true
        Layout.leftMargin: 4
        Layout.topMargin: 6
    }

    RowLayout {
        visible: !checksumsTab.loading && checksumsTab.md5Text.length > 0
        Layout.fillWidth: true
        spacing: 8

        Loaf.TextField {
            Layout.fillWidth: true
            placeholderText: qsTr("Paste an expected MD5 or SHA-256")
            text: checksumsTab.compareHash
            onTextChanged: checksumsTab.compareHashEdited(text)
        }

        Rectangle {
            id: matchBadge
            visible: checksumsTab.trimmedCompareHash.length > 0
            implicitHeight: 32
            implicitWidth: matchRow.implicitWidth + 24
            radius: 16
            color: checksumsTab.checksumMatches ? checksumsTab.appTheme.primaryContainer : checksumsTab.appTheme.dangerContainer

            RowLayout {
                id: matchRow
                anchors.centerIn: parent
                spacing: 6

                Loaf.Icon {
                    name: checksumsTab.checksumMatches ? "check" : "x"
                    size: 14
                    color: checksumsTab.checksumMatches ? checksumsTab.appTheme.primaryContainerFg : checksumsTab.appTheme.danger
                }

                Text {
                    text: checksumsTab.checksumMatches ? qsTr("Match") : qsTr("Mismatch")
                    color: checksumsTab.checksumMatches ? checksumsTab.appTheme.primaryContainerFg : checksumsTab.appTheme.danger
                    font.pixelSize: checksumsTab.appTheme.fs(12)
                    font.bold: true
                }
            }
        }
    }
}
