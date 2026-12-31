// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The change is in force, and goes back unless somebody says that everything still works. The one who counts is systemd, not this window.
Sheet {
    id: sheet
    required property var app
    readonly property var desk: app.desk
    z: 45
    glyph: "shield"
    title: qsTr("Does everything still work?")
    dismissable: false
    cardWidth: Theme.px(440)
    first: back // Enter alone isn't a yes
    onOpenChanged: if (!open) app.rest()
    Item {
        width: parent.width
        height: Theme.px(96)
        Text { objectName: "left"; anchors { horizontalCenter: parent.horizontalCenter; top: parent.top } textFormat: Text.PlainText; text: sheet.desk.left; color: sheet.desk.left <= 5 ? Theme.danger : Theme.text; font { pixelSize: Theme.px(46); weight: Font.DemiBold; features: ({ "tnum": 1 }) } Accessible.role: Accessible.StaticText; Accessible.name: qsTr("%n second(s) left", "", sheet.desk.left) }
        Rectangle {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; bottomMargin: 14 }
            height: 6
            radius: 3
            color: Theme.track
            Rectangle { width: parent.width * Math.min(1, sheet.desk.left / 20); height: 6; radius: 3; color: sheet.desk.left <= 5 ? Theme.danger : Theme.accent; Behavior on width { NumberAnimation { duration: Theme.calm } } }
        }
    }
    Text { width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.12; textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: Theme.px(13); text: qsTr("Try what you need: a page on the internet, the VPN, your phone, a folder in the network. Without an answer everything goes back to how it was.") }
    buttons: [
        PillButton { objectName: "keep"; primary: true; text: qsTr("It works, keep it"); onClicked: sheet.desk.keep() },
        PillButton { id: back; objectName: "back"; text: qsTr("Go back"); onClicked: sheet.desk.undo() }
    ]
}
