// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// What may come in, and what may go out.
Item {
    id: page
    required property var app
    readonly property var desk: app.desk
    readonly property Item home: list.count ? list : add
    readonly property bool wide: width > Theme.px(560)

    function edit(item) { app.edit(item); }
    function menu(item, at) {
        app.menu([{ name: qsTr("Edit…"), glyph: "edit", act: () => page.edit(item) }, { name: item.allow ? qsTr("Block it instead") : qsTr("Let it in instead"), glyph: item.allow ? "block" : "check", act: () => desk.save(item.index, Object.assign({}, item, { allow: !item.allow })) }, { name: qsTr("Remove"), glyph: "delete", danger: true, line: true, act: () => desk.remove(item.index) }], at);
    }

    Item {
        id: head
        width: parent.width
        height: Math.max(explain.height, add.height)
        Words { id: explain; anchors.verticalCenter: parent.verticalCenter; x: 4; width: parent.width - (add.visible ? add.width + 16 : 4); text: page.desk.now.foreign ? qsTr("Another user confirmed the rules. They are shown in Firewall, with a password.") : page.app.editable ? qsTr("Everything else from the network is kept out. Blocking counts more than letting in, whatever the order.") : page.desk.now.known && !page.desk.now.installed ? qsTr("These rules come with the app. They count, and can be changed, once the part that runs as root is installed.") : qsTr("The rules can't be changed now.") }
        PillButton { id: add; visible: page.app.editable; anchors { right: parent.right; verticalCenter: parent.verticalCenter } glyph: "add"; primary: true; text: page.wide ? qsTr("New rule") : qsTr("New"); onClicked: page.app.edit(page.desk.blank()) }
    }
    ListView {
        id: list
        visible: !page.desk.now.foreign
        anchors { fill: parent; topMargin: head.height + 12 }
        model: page.desk.rules
        clip: true
        spacing: 6
        boundsBehavior: Flickable.StopAtBounds
        acceptedButtons: Qt.NoButton
        activeFocusOnTab: true
        highlightMoveDuration: 0
        currentIndex: -1
        bottomMargin: 10
        onActiveFocusChanged: if (activeFocus && currentIndex < 0 && count) currentIndex = 0
        Keys.onReturnPressed: if (page.app.editable && currentIndex >= 0) page.edit(model.at(currentIndex))
        Keys.onDeletePressed: if (page.app.editable && currentIndex >= 0) page.desk.remove(model.at(currentIndex).index)
        Keys.onMenuPressed: if (page.app.editable && currentIndex >= 0) page.menu(model.at(currentIndex), currentItem.mapToItem(null, 60, Theme.px(36)))
        delegate: Rectangle {
            id: row
            required property var item
            required property int index
            readonly property color tint: item.allow ? Theme.good : Theme.danger
            objectName: "rule"
            width: list.width
            height: words.height + 22
            radius: 14
            color: area.containsMouse ? Theme.hover : Theme.card
            border.width: ListView.isCurrentItem && list.activeFocus ? 2 : 1
            border.color: ListView.isCurrentItem && list.activeFocus ? Theme.accent : Theme.edge
            Accessible.role: Accessible.ListItem
            Accessible.name: title.text + ", " + note.text
            Accessible.onPressAction: if (page.app.editable) page.edit(item)
            MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; enabled: page.app.editable; acceptedButtons: Qt.LeftButton | Qt.RightButton; onClicked: mouse => { list.currentIndex = row.index; list.forceActiveFocus(); mouse.button === Qt.RightButton ? page.menu(row.item, mapToItem(null, mouse.x, mouse.y)) : page.edit(row.item); } }
            Rectangle { id: mark; x: 12; anchors.verticalCenter: parent.verticalCenter; width: Theme.px(32); height: width; radius: 11; color: Qt.alpha(row.tint, 0.16); Glyph { anchors.centerIn: parent; size: Theme.px(18); name: row.item.allow ? (row.item.out ? "upload" : "download") : "block"; color: row.tint } }
            Column {
                id: words
                anchors { left: mark.right; leftMargin: 12; right: more.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                spacing: 2
                Text { id: title; width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; color: Theme.text; font { pixelSize: Theme.px(13); weight: Font.DemiBold } text: (row.item.out ? (row.item.allow ? qsTr("Let out: %1") : qsTr("Don't let out: %1")) : row.item.allow ? qsTr("Let in: %1") : qsTr("Keep out: %1")).arg(row.item.name) }
                Text { id: note; width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: Theme.px(11); text: [Say.where(row.item) + ", " + Say.from(row.item), row.item.spans, !row.item.out && row.item.spans && !row.item.waits ? qsTr("nothing listens there now") : ""].filter(t => t).join("  ·  ") }
            }
            GlyphButton { id: more; visible: page.app.editable; anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter } activeFocusOnTab: false; glyph: "delete"; label: qsTr("Remove"); onClicked: page.desk.remove(row.item.index) }
        }
    }
    Thumb { list: list }
    Column {
        visible: list.visible && list.count === 0
        anchors.centerIn: parent
        spacing: 10
        Glyph { anchors.horizontalCenter: parent.horizontalCenter; size: Theme.px(40); name: "lock"; color: Theme.faint }
        Text { textFormat: Text.PlainText; text: qsTr("No rule: nobody gets in"); color: Theme.dim; font.pixelSize: Theme.px(13) }
    }
}
