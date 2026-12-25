// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Home or public: one of the two.
Row {
    id: pair
    property bool home: false
    property bool enter: true
    signal picked(bool home)
    spacing: 6
    Chip { glyph: "home"; text: qsTr("Home"); set: pair.home; tint: Theme.good; enter: pair.enter; Accessible.checkable: true; Accessible.checked: pair.home; onClicked: pair.picked(true) }
    Chip { glyph: "public"; text: qsTr("Public"); set: !pair.home; tint: Theme.warning; enter: pair.enter; Accessible.checkable: true; Accessible.checked: !pair.home; onClicked: pair.picked(false) }
}
