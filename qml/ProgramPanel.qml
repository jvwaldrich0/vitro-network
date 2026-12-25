// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// One program: its last minute, and each of its connections.
Rectangle {
    id: panel
    required property var app
    readonly property var desk: app.desk
    signal closed
    property var it: ({}) // stays while it fades out
    Connections { target: panel.desk; function onRead() { if (panel.desk.opened && panel.desk.program.key !== undefined) panel.it = panel.desk.program; } }
    radius: 18
    color: Theme.row
    border.color: Theme.edge
    MouseArea { anchors.fill: parent } // the window isn't moved from here

    Item {
        id: head
        x: 14
        y: 12
        width: parent.width - 28
        height: 40
        Picture { id: face; anchors.verticalCenter: parent.verticalCenter; size: 32; icon: panel.it.icon ?? ""; glyph: (panel.it.key ?? "").startsWith("run:") ? "terminal" : "settings" }
        Column {
            anchors { left: face.right; leftMargin: 11; right: shut.left; rightMargin: 6; verticalCenter: parent.verticalCenter }
            spacing: 1
            Text { width: parent.width; elide: Text.ElideRight; text: panel.it.key === undefined ? "" : Say.program(panel.it); textFormat: Text.PlainText; color: Theme.text; font { pixelSize: 15; weight: Font.DemiBold } }
            Text { textFormat: Text.PlainText; width: parent.width; elide: Text.ElideRight; text: qsTr("%n connection(s)", "", panel.it.flows ?? 0) + (panel.it.open ? "  ·  " + qsTr("%n open port(s)", "", panel.it.open) : ""); color: Theme.dim; font.pixelSize: 11 }
        }
        GlyphButton { id: shut; anchors { right: parent.right; verticalCenter: parent.verticalCenter } glyph: "close"; label: qsTr("Close"); onClicked: panel.closed() }
    }
    Column {
        id: numbers
        x: 14
        y: 62
        width: parent.width - 28
        spacing: 8
        Item {
            width: parent.width
            height: 18
            Text { textFormat: Text.PlainText; text: "↓ " + Say.rate(panel.it.down) + "   ↑ " + Say.rate(panel.it.up); color: Theme.text; font { pixelSize: 13; weight: Font.DemiBold; features: ({ "tnum": 1 }) } }
            Text { textFormat: Text.PlainText; anchors.right: parent.right; text: qsTr("%1 so far").arg("↓ " + Say.bytes(panel.it.totalDown) + "   ↑ " + Say.bytes(panel.it.totalUp)); color: Theme.dim; font { pixelSize: 12; features: ({ "tnum": 1 }) } }
        }
        Trace { width: parent.width; height: 48; least: 10000; tint: Theme.accent; other: Theme.upward; values: panel.it.pastDown ?? []; others: panel.it.pastUp ?? []; say: v => Say.rate(v) }
        Words { visible: text !== ""; font.pixelSize: 11; text: !panel.it.key ? "" : panel.it.key.startsWith("user:") ? qsTr("The kernel tells whose these connections are, but only root can see of which program.") : panel.it.key.startsWith("mine:") ? qsTr("Of a program of yours that doesn't let itself be looked at.") : panel.it.key === "gone:" ? qsTr("Connections that came and went between two readings, or whose program closed them already. The kernel still counts their bytes, but doesn't tell whose they were.") : "" }
    }
    ListView {
        id: list
        anchors { fill: parent; topMargin: numbers.y + numbers.height + 10; leftMargin: 8; rightMargin: 8; bottomMargin: more.visible ? 34 : 8 }
        model: panel.desk.connections
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        reuseItems: true
        activeFocusOnTab: true
        highlightMoveDuration: 0
        currentIndex: -1
        Keys.onReturnPressed: { const it = model.at(currentIndex); if (it.ip) panel.menu(it, mapToItem(null, 40, 60)); }
        Keys.onEscapePressed: panel.closed()
        delegate: Item {
            id: row
            required property var item
            required property int index
            readonly property string name: panel.desk.names[item.ip] ?? ""
            width: list.width
            height: 46
            Accessible.role: Accessible.ListItem
            Accessible.name: (name || item.ip) + ", " + item.port
            Accessible.onPressAction: panel.menu(item, mapToItem(null, 40, 40))
            Rectangle { anchors.fill: parent; radius: 11; color: area.containsMouse ? Theme.hover : "transparent"; border.width: row.ListView.isCurrentItem && list.activeFocus ? 2 : 0; border.color: Theme.accent }
            MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.LeftButton | Qt.RightButton; onClicked: mouse => { list.currentIndex = row.index; list.forceActiveFocus(); panel.menu(row.item, mapToItem(null, mouse.x, mouse.y)); } }
            Glyph { id: mark; x: 8; anchors.verticalCenter: parent.verticalCenter; size: 15; name: ({ internet: "public", "private": "lan", inside: "dns", self: "laptop-mac" })[row.item.where] ?? "public"; color: Theme.dim }
            Column {
                anchors { left: mark.right; leftMargin: 9; right: speeds.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                spacing: 1
                Text { width: parent.width; elide: row.name.length > 1 ? Text.ElideLeft : Text.ElideRight; text: row.name.length > 1 ? row.name : row.item.ip; textFormat: Text.PlainText; color: Theme.text; font { pixelSize: 12; features: ({ "tnum": 1 }) } }
                Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; color: Theme.dim; font { pixelSize: 11; features: ({ "tnum": 1 }) } text: [(row.item.udp ? "UDP " : "TCP ") + row.item.port + (row.item.service ? " " + row.item.service : ""), row.item.delay >= 0 ? Say.ms(row.item.delay) : "", row.item.process.toLowerCase() !== (panel.it.name ?? "").toLowerCase() ? row.item.process : ""].filter(t => t).join("  ·  ") }
            }
            Column {
                id: speeds
                anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                spacing: 1
                Text { textFormat: Text.PlainText; anchors.right: parent.right; text: row.item.told ? (row.item.down + row.item.up >= 1 ? "↓ " + Say.rate(row.item.down) + "  ↑ " + Say.rate(row.item.up) : "") : qsTr("not measured"); color: row.item.told ? Theme.text : Theme.faint; font { pixelSize: 11; features: ({ "tnum": 1 }) } }
                Text { textFormat: Text.PlainText; visible: row.item.told; anchors.right: parent.right; text: qsTr("%1 since it began").arg("↓ " + Say.bytes(row.item.totalDown) + "  ↑ " + Say.bytes(row.item.totalUp)); color: Theme.dim; font { pixelSize: 11; features: ({ "tnum": 1 }) } }
            }
        }
    }
    Thumb { list: list }
    function menu(item, at) {
        const all = [], name = panel.desk.names[item.ip];
        if (item.where !== "self" && name === undefined)
            all.push({ name: qsTr("Ask for its name"), glyph: "label", act: () => panel.ask(item.ip) });
        else if (name === "")
            all.push({ name: qsTr("It has no name"), glyph: "label", off: true, act: () => {} });
        all.push({ name: qsTr("Copy the address"), glyph: "content-copy", act: () => panel.app.copy(item.ip) });
        if (name && name.length > 1)
            all.push({ name: qsTr("Copy the name"), glyph: "content-copy", act: () => panel.app.copy(name) });
        if (item.pid)
            all.push({ name: qsTr("%1, process %2").arg(item.process).arg(item.pid), glyph: "terminal", line: true, off: true, act: () => {} });
        if (item.age >= 0)
            all.push({ name: qsTr("Open for %1").arg(Say.age(item.age)), glyph: "hourglass-empty", off: true, line: !item.pid, act: () => {} });
        panel.app.menu(all, at);
    }
    property bool told: false
    function ask(ip) {
        if (told)
            return desk.askName(ip);
        app.ask(qsTr("Ask for the name of %1?").arg(ip), qsTr("The question goes to the DNS server that your computer uses, so whoever runs that one sees it. The one at the address doesn't, unless it runs its own names. The answer is what the owner of the address wrote, and doesn't have to be true."), [{ name: qsTr("Ask"), glyph: "label", act: () => { told = true; desk.askName(ip); } }], "label");
    }
    Words { id: more; visible: panel.desk.hidden > 0; anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 12 } horizontalAlignment: Text.AlignHCenter; font.pixelSize: 11; text: qsTr("And %n more. Search to find one.", "", panel.desk.hidden) }
}
