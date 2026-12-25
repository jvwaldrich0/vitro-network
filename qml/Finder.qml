// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Searches in a list as it is typed.
TextBox {
    id: finder
    required property var desk
    required property Item list
    height: 36
    atRight: false
    hint: qsTr("Search")
    input.leftPadding: 24
    room: text ? 24 : 0
    onTextChanged: { desk.words = text; list.positionViewAtBeginning(); }
    onAccepted: if (list.count) { list.currentIndex = 0; list.forceActiveFocus(); }
    Keys.onDownPressed: { list.currentIndex = 0; list.forceActiveFocus(); }
    Keys.onEscapePressed: { text = ""; list.forceActiveFocus(); }
    function type(event) { // typing in the list searches
        if (event.text.length !== 1 || event.text <= " " || event.key === Qt.Key_Delete || event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
            return;
        text = event.text;
        input.forceActiveFocus();
        input.cursorPosition = 1;
        event.accepted = true;
    }
    Connections { target: finder.desk; function onChanged() { if (finder.desk.words !== finder.text && !finder.input.activeFocus) finder.text = finder.desk.words; } }
    Glyph { x: 12; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 16; color: Theme.dim }
    GlyphButton { visible: finder.text !== ""; anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } width: 24; height: 24; size: 15; glyph: "close"; label: qsTr("Clear"); onClicked: { finder.text = ""; finder.input.forceActiveFocus(); } }
}
