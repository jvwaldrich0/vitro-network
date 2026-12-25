// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The pages, and the speed while another one than Traffic is open.
Item {
    id: side
    required property var app
    readonly property var now: app.desk.now

    component Entry: Rectangle {
        id: entry
        required property var modelData
        readonly property bool on: side.app.page === modelData.id
        readonly property string count: ({ traffic: side.now.connections || "", ports: side.now.open || "" })[modelData.id] ?? ""
        width: parent.width
        height: 32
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
        Glyph { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 17; name: entry.modelData.glyph; color: entry.on ? Theme.accent : Theme.dim }
        Text { textFormat: Text.PlainText; anchors { left: parent.left; leftMargin: 36; right: number.left; rightMargin: 6; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: entry.modelData.name; color: Theme.text; font { pixelSize: 13; weight: entry.on ? Font.DemiBold : Font.Normal } }
        Text { id: number; textFormat: Text.PlainText; anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter } text: entry.count; color: Theme.dim; font { pixelSize: 11; features: ({ "tnum": 1 }) } }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; onClicked: side.app.go(entry.modelData.id) }
    }
    Column {
        anchors { fill: parent; topMargin: 46; leftMargin: 8; rightMargin: 8 }
        spacing: 2
        Repeater { model: side.app.pages; Entry {} }
    }
    Column {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 18; bottomMargin: 16 }
        spacing: 6
        visible: opacity > 0
        opacity: side.app.page === "traffic" ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: Theme.calm } }
        component Speed: Row {
            property string glyph
            property color tint
            property real value
            spacing: 7
            Glyph { anchors.verticalCenter: parent.verticalCenter; size: 14; name: parent.glyph; color: parent.tint }
            Text { textFormat: Text.PlainText; text: Say.rate(parent.value); color: Theme.text; font { pixelSize: 12; features: ({ "tnum": 1 }) } }
        }
        Speed { glyph: "arrow-downward"; tint: Theme.accent; value: side.now.down ?? 0 }
        Speed { glyph: "arrow-upward"; tint: Theme.upward; value: side.now.up ?? 0 }
    }
}
