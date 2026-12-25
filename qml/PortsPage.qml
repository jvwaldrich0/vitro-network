// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// What waits on this computer for somebody to connect, and from where that is possible.
Item {
    id: page
    required property var app
    readonly property var desk: app.desk
    property alias finder: finder
    readonly property Item home: list
    readonly property int open: desk.now.open ?? 0
    readonly property bool wide: width > 520

    function group(item) { return item.temporary ? "temporary" : item.reach; }
    function menu(item, at) {
        app.menu([{ name: qsTr("Copy the port"), glyph: "content-copy", act: () => app.copy(String(item.port)) }, { name: qsTr("Its connections"), glyph: "swap-vert", act: () => { desk.opened = item.program; app.go("traffic"); } }].concat(item.pid ? [{ name: qsTr("%1, process %2").arg(item.process).arg(item.pid), glyph: "terminal", line: true, off: true, act: () => {} }] : []), at);
    }

    Card {
        id: hero
        width: parent.width
        Row {
            width: parent.width
            spacing: 14
            Rectangle {
                width: 42
                height: 42
                radius: 14
                color: Qt.alpha(page.open ? Theme.accent : Theme.good, 0.2)
                Glyph { anchors.centerIn: parent; size: 22; name: page.open ? "public" : "lock"; color: page.open ? Theme.accent : Theme.good }
            }
            Column {
                width: parent.width - 56
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap; text: page.open ? qsTr("%n port(s) open to the network", "", page.open) : qsTr("No port is open to the network"); color: Theme.text; font { pixelSize: 16; weight: Font.DemiBold } }
                Words { text: qsTr("This is what programs wait for. A firewall can still keep others out: only root can see its rules, so they aren't looked at here.") }
            }
        }
    }
    Finder { id: finder; desk: page.desk; list: list; y: hero.height + 12; width: Math.min(300, parent.width); hint: qsTr("Program, service or port") }
    ListView {
        id: list
        anchors { fill: parent; topMargin: finder.y + finder.height + 6 }
        model: page.desk.doors
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        acceptedButtons: Qt.NoButton
        activeFocusOnTab: true
        highlightMoveDuration: 0
        currentIndex: -1
        bottomMargin: 10
        Keys.onReturnPressed: { const it = model.at(currentIndex); if (it.port) page.menu(it, currentItem.mapToItem(null, 60, 36)); }
        Keys.onEscapePressed: finder.text = ""
        Keys.onPressed: event => finder.type(event)
        delegate: Column {
            id: row
            required property var item
            required property int index
            readonly property string kind: page.group(item)
            property bool first: false // of its group; asked again when the list was read
            function look() { first = index === 0 || page.group(page.desk.doors.at(index - 1)) !== kind; }
            onKindChanged: look()
            Component.onCompleted: look()
            Connections { target: page.desk.doors; function onCounted() { row.look(); } }
            width: list.width
            Text { textFormat: Text.PlainText; visible: row.first; height: 34; leftPadding: 8; verticalAlignment: Text.AlignVCenter; color: Theme.dim; font { pixelSize: 11; weight: Font.DemiBold } text: ({ network: qsTr("Open to the network"), inside: qsTr("Only for containers and virtual machines"), self: qsTr("Only for this computer"), temporary: qsTr("For a moment: UDP of programs that wait for an answer") })[row.kind] }
            Item {
                width: parent.width
                height: 42
                Accessible.role: Accessible.ListItem
                Accessible.name: row.item.port + " " + row.item.service + ", " + Say.program(row.item)
                Accessible.onPressAction: page.menu(row.item, mapToItem(null, 60, 36))
                Rectangle { anchors.fill: parent; radius: 11; color: area.containsMouse ? Theme.hover : "transparent"; border.width: row.ListView.isCurrentItem && list.activeFocus ? 2 : 0; border.color: Theme.accent }
                MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.LeftButton | Qt.RightButton; onClicked: mouse => { list.currentIndex = row.index; list.forceActiveFocus(); page.menu(row.item, mapToItem(null, mouse.x, mouse.y)); } }
                Text { id: number; textFormat: Text.PlainText; x: 8; width: 52; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignRight; text: row.item.port; color: row.kind === "network" ? Theme.accent : Theme.dim; font { pixelSize: 14; weight: Font.DemiBold; features: ({ "tnum": 1 }) } }
                Text { textFormat: Text.PlainText; x: 68; width: 30; anchors.verticalCenter: parent.verticalCenter; text: row.item.udp ? "UDP" : "TCP"; color: Theme.dim; font.pixelSize: 10 }
                Picture { id: face; x: 104; anchors.verticalCenter: parent.verticalCenter; size: 20; icon: row.item.icon; glyph: row.item.program.startsWith("run:") ? "terminal" : "settings" }
                Text { anchors { left: face.right; leftMargin: 9; right: service.left; rightMargin: 8; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: Say.program(row.item); textFormat: Text.PlainText; color: Theme.text; font.pixelSize: 13 }
                Text { id: service; anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter } width: Math.min(implicitWidth, parent.width * 0.42); horizontalAlignment: Text.AlignRight; elide: Text.ElideRight; textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: 11; text: [row.item.service, page.wide ? row.item.at : ""].filter(t => t).join("  ·  ") }
            }
        }
    }
    Thumb { list: list }
    Column {
        visible: list.count === 0
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(list.y + 40, parent.height * 0.5)
        spacing: 10
        Glyph { anchors.horizontalCenter: parent.horizontalCenter; size: 40; name: finder.text ? "search" : "lock"; color: Theme.faint }
        Text { textFormat: Text.PlainText; text: finder.text ? qsTr("Nothing found") : qsTr("No program waits for a connection"); color: Theme.dim; font.pixelSize: 13 }
    }
}
