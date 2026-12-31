// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Something to type in a terminal.
Rectangle {
    id: command
    required property var app
    required property string text
    width: parent?.width ?? 0
    height: Math.max(Theme.px(36), words.height + 18)
    radius: 11
    color: Theme.field
    border.color: Theme.line
    TextEdit { id: words; anchors { left: parent.left; leftMargin: 12; right: button.left; rightMargin: 8; verticalCenter: parent.verticalCenter } readOnly: true; selectByMouse: true; activeFocusOnTab: false; wrapMode: TextEdit.Wrap; text: command.text; textFormat: TextEdit.PlainText; color: Theme.text; selectionColor: Qt.alpha(Theme.accent, 0.5); font { family: "monospace"; pixelSize: Theme.px(12) } }
    GlyphButton { id: button; anchors { right: parent.right; rightMargin: 5; verticalCenter: parent.verticalCenter } glyph: "content-copy"; label: qsTr("Copy"); onClicked: command.app.copy(command.text) }
}
