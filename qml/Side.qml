// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The pages, and whether it protects.
Item {
    id: side
    required property var app
    readonly property var now: app.desk.now

    component Entry: Rectangle {
        id: entry
        required property var modelData
        readonly property bool on: side.app.page === modelData.id
        readonly property string count: ({ rules: side.app.desk.rules.count || "", programs: side.app.desk.found.open || "" })[modelData.id] ?? ""
        width: parent.width
        height: Theme.px(32)
        radius: 10
        color: on ? Qt.alpha(Theme.accent, Theme.dark ? 0.24 : 0.16) : area.containsMouse ? Theme.hover : "transparent"
        Behavior on color { ColorAnimation { duration: Theme.quick } }
        border.width: activeFocus ? 2 : 0
        border.color: Theme.accent
        activeFocusOnTab: true
        Accessible.role: Accessible.ListItem
        Accessible.name: modelData.name
        Accessible.onPressAction: side.app.go(modelData.id)
        Keys.onReturnPressed: side.app.go(modelData.id)
        Keys.onSpacePressed: side.app.go(modelData.id)
        Glyph { x: 10; anchors.verticalCenter: parent.verticalCenter; size: Theme.px(17); name: entry.modelData.glyph; color: entry.on ? Theme.accent : Theme.dim }
        Text { textFormat: Text.PlainText; anchors { left: parent.left; leftMargin: 19 + Theme.px(17); right: number.left; rightMargin: 6; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: entry.modelData.name; color: Theme.text; font { pixelSize: Theme.px(13); weight: entry.on ? Font.DemiBold : Font.Normal } }
        Text { id: number; textFormat: Text.PlainText; anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter } text: entry.count; color: Theme.dim; font { pixelSize: Theme.px(11); features: ({ "tnum": 1 }) } }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; onClicked: side.app.go(entry.modelData.id) }
    }
    Column {
        anchors { fill: parent; topMargin: 32 + Theme.px(14); leftMargin: 8; rightMargin: 8 }
        spacing: 2
        Repeater { model: side.app.pages; Entry {} }
    }
    Row { // whether it protects, whatever the page is
        readonly property bool good: side.now.on === true && side.now.works === true
        anchors { left: parent.left; bottom: parent.bottom; margins: 18; bottomMargin: 18 }
        spacing: 7
        Glyph { anchors.verticalCenter: parent.verticalCenter; size: Theme.px(15); name: "shield"; color: parent.good ? Theme.good : side.now.on ? Theme.danger : Theme.dim }
        Text { objectName: "standing"; textFormat: Text.PlainText; text: !side.now.known ? "" : side.now.trial ? qsTr("On trial") : parent.good ? qsTr("Protecting") : side.now.on ? qsTr("Not protecting") : qsTr("Off"); color: Theme.text; font.pixelSize: Theme.px(12) }
    }
}
