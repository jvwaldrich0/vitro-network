// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Which program talks, how fast, and with whom.
Item {
    id: page
    required property var app
    readonly property var desk: app.desk
    readonly property var now: desk.now
    property alias finder: finder
    readonly property Item home: list
    readonly property string opened: desk.opened
    readonly property bool split: width >= 660
    property real reveal: opened ? 1 : 0
    Behavior on reveal { NumberAnimation { duration: Theme.calm; easing.type: Easing.OutCubic } }
    readonly property int whole: split ? Math.min(400, width * 0.47) : width
    readonly property int listWidth: width - (split ? Math.round((whole + 12) * reveal) : 0)
    readonly property var columns: { // which ones fit
        const all = [["speed", 164], ["total", 84], ["flows", 84]];
        let room = listWidth - 14 - 170;
        const out = {};
        let x = listWidth - 14;
        const kept = all.filter(([name, w], i) => (room -= w) >= 0 || !i);
        for (const name of ["flows", "total", "speed"]) {
            const c = kept.find(k => k[0] === name);
            if (c)
                out[name] = { x: x -= c[1], w: c[1] };
        }
        out.end = x;
        return out;
    }
    function open(key) { desk.opened = desk.opened === key ? "" : key; }
    function menu(item, at) {
        app.menu([{ name: qsTr("Details"), symbol: "Enter", glyph: "info", act: () => { desk.opened = item.key; } }, { name: qsTr("Copy the name"), glyph: "content-copy", act: () => app.copy(Say.program(item)) }], at);
    }
    property string chosen // the line that the keyboard is on goes with its program when the order changes
    property bool moving: false

    Card { // all of it
        id: hero
        visible: page.split || page.reveal < 1
        opacity: page.split ? 1 : 1 - page.reveal
        width: page.listWidth
        Item {
            width: parent.width
            height: 34
            component Big: Row {
                property string glyph
                property color tint
                property string value
                spacing: 7
                Glyph { anchors.verticalCenter: parent.verticalCenter; size: 20; name: parent.glyph; color: parent.tint }
                Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: parent.value; color: Theme.text; font { pixelSize: page.listWidth > 420 ? 23 : 18; weight: Font.DemiBold; features: ({ "tnum": 1 }) } }
            }
            Big { id: falling; glyph: "arrow-downward"; tint: Theme.accent; value: Say.rate(page.now.down); Accessible.name: qsTr("Received: %1").arg(value) }
            Big { x: Math.max(falling.width + 24, 164); glyph: "arrow-upward"; tint: Theme.upward; value: Say.rate(page.now.up); Accessible.name: qsTr("Sent: %1").arg(value) }
            Text { textFormat: Text.PlainText; visible: hero.width > 540; anchors { right: parent.right; verticalCenter: parent.verticalCenter } horizontalAlignment: Text.AlignRight; text: qsTr("Since the window is open") + "\n↓ " + Say.bytes(page.now.totalDown) + "   ↑ " + Say.bytes(page.now.totalUp); color: Theme.dim; font { pixelSize: 11; features: ({ "tnum": 1 }) } }
        }
        Trace { width: parent.width; height: page.height > 620 ? 84 : 48; least: 10000; tint: Theme.accent; other: Theme.upward; values: page.now.pastDown ?? []; others: page.now.pastUp ?? []; say: v => Say.rate(v) }
    }
    Finder {
        id: finder
        desk: page.desk
        list: list
        visible: hero.visible
        opacity: hero.opacity
        y: hero.height + 12
        width: Math.min(300, page.listWidth - filter.width - 10)
        hint: qsTr("Program, address or port")
    }
    Chip {
        id: filter
        visible: hero.visible
        opacity: hero.opacity
        anchors.verticalCenter: finder.verticalCenter
        x: page.listWidth - width
        set: page.desk.inside
        tint: Theme.accent
        glyph: page.desk.inside ? "check" : "laptop-mac"
        text: page.listWidth > 480 ? qsTr("Also inside this computer") : qsTr("Also inside")
        onClicked: page.desk.inside = !page.desk.inside
        HoverHandler { id: over }
        Tip { shown: over.hovered; text: qsTr("Between programs of this computer, its containers and its virtual machines") }
    }
    Item {
        id: head
        y: finder.y + finder.height + 8
        visible: hero.visible
        opacity: hero.opacity
        width: page.listWidth
        height: 26
        component Title: Item {
            id: title
            required property string column
            required property string text
            property bool atRight: true
            readonly property var place: page.columns[column] ?? { x: 8, w: 90 }
            readonly property bool on: page.desk.sort === column
            visible: column === "name" || page.columns[column] !== undefined
            x: place.x
            width: place.w
            height: parent.height
            activeFocusOnTab: visible
            Accessible.role: Accessible.ColumnHeader
            Accessible.name: qsTr("Sort by %1").arg(text)
            Accessible.onPressAction: page.desk.sortBy(column)
            Keys.onSpacePressed: page.desk.sortBy(column)
            Keys.onReturnPressed: page.desk.sortBy(column)
            Rectangle { visible: title.activeFocus; anchors { fill: parent; rightMargin: -6 } radius: 7; color: "transparent"; border.color: Theme.accent; border.width: 2 }
            Text { id: words; textFormat: Text.PlainText; anchors { verticalCenter: parent.verticalCenter; right: title.atRight ? parent.right : undefined; left: title.atRight ? undefined : parent.left; leftMargin: 4 } text: title.text; color: title.on || touch.containsMouse ? Theme.text : Theme.dim; font { pixelSize: 11; weight: Font.DemiBold } }
            Glyph { visible: title.on; anchors { verticalCenter: parent.verticalCenter; right: title.atRight ? words.left : undefined; left: title.atRight ? undefined : words.right; margins: 2 } name: page.desk.down ? "arrow-downward" : "arrow-upward"; size: 11; color: Theme.accent }
            MouseArea { id: touch; anchors.fill: parent; hoverEnabled: true; onClicked: page.desk.sortBy(title.column) }
        }
        Title { column: "name"; text: qsTr("Program"); atRight: false }
        Title { column: "speed"; text: qsTr("Speed") }
        Title { column: "total"; text: qsTr("Total") }
        Title { column: "flows"; text: qsTr("Open") }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
    }
    ListView {
        id: list
        anchors { fill: parent; topMargin: head.y + head.height + 4; rightMargin: page.width - page.listWidth; bottomMargin: foot.visible ? foot.height + 6 : 0 }
        visible: hero.visible
        opacity: hero.opacity
        enabled: page.split || !page.opened
        acceptedButtons: Qt.NoButton
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        reuseItems: true
        highlightMoveDuration: 0
        activeFocusOnTab: true
        bottomMargin: 10
        currentIndex: -1
        onCurrentIndexChanged: if (!page.moving) page.chosen = page.desk.programs.at(currentIndex).key ?? ""
        model: page.desk.programs
        Connections {
            target: page.desk.programs
            function onCounted() {
                page.moving = true;
                list.currentIndex = page.chosen ? page.desk.programs.find(page.chosen) : -1;
                page.moving = false;
            }
        }
        delegate: Item {
            id: row
            required property var item
            required property int index
            readonly property bool on: page.opened === item.key
            width: list.width
            height: 38
            Accessible.role: Accessible.ListItem
            Accessible.name: Say.program(item) + ", " + qsTr("Received: %1").arg(Say.rate(item.down)) + ", " + qsTr("Sent: %1").arg(Say.rate(item.up))
            Accessible.onPressAction: page.open(item.key)
            component Cell: Text {
                property string column
                readonly property var place: page.columns[column]
                visible: place !== undefined
                x: place?.x ?? 0
                width: place?.w ?? 0
                anchors.verticalCenter: parent.verticalCenter
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
                textFormat: Text.PlainText
                color: Theme.dim
                font { pixelSize: 12; features: ({ "tnum": 1 }) }
            }
            Rectangle {
                anchors.fill: parent
                radius: 11
                color: row.on ? Qt.alpha(Theme.accent, Theme.dark ? 0.22 : 0.14) : area.containsMouse ? Theme.hover : "transparent"
                border.width: row.ListView.isCurrentItem && list.activeFocus ? 2 : 0
                border.color: Theme.accent
            }
            MouseArea {
                id: area
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: mouse => {
                    list.currentIndex = row.index;
                    list.forceActiveFocus();
                    mouse.button === Qt.RightButton ? page.menu(row.item, mapToItem(null, mouse.x, mouse.y)) : page.open(row.item.key);
                }
            }
            Picture { id: face; x: 8; anchors.verticalCenter: parent.verticalCenter; size: 22; icon: row.item.icon; glyph: row.item.key.startsWith("run:") ? "terminal" : "settings" }
            Text { id: name; anchors { left: face.right; leftMargin: 9; verticalCenter: parent.verticalCenter } width: Math.min(implicitWidth, page.columns.end - x - 6 - (untold.visible ? 40 : 0)); elide: Text.ElideRight; text: Say.program(row.item); textFormat: Text.PlainText; color: Theme.text; font { pixelSize: 13; weight: Font.Medium } }
            Rectangle {
                id: untold
                visible: row.item.untold > 0 && page.columns.end - name.x > 130
                anchors { left: name.right; leftMargin: 7; verticalCenter: parent.verticalCenter }
                width: tag.width + 10
                height: 16
                radius: 5
                color: Theme.action
                Text { id: tag; textFormat: Text.PlainText; anchors.centerIn: parent; text: "UDP"; color: Theme.dim; font.pixelSize: 9 }
                HoverHandler { id: why }
                Tip { shown: why.hovered; text: qsTr("It also uses UDP, which isn't in these numbers") }
            }
            Cell { column: "speed"; visible: row.item.down + row.item.up >= 1; color: Theme.text; text: "↓ " + Say.rate(row.item.down) + (page.columns.speed.w > 150 ? "  ↑ " + Say.rate(row.item.up) : "") }
            Cell { column: "total"; text: row.item.totalDown + row.item.totalUp ? Say.bytes(row.item.totalDown + row.item.totalUp) : "" }
            Cell { column: "flows"; text: row.item.flows || "" }
        }
        Keys.onReturnPressed: page.open(page.desk.programs.at(currentIndex).key ?? "")
        Keys.onEscapePressed: page.opened ? page.desk.opened = "" : finder.text = ""
        Keys.onPressed: event => finder.type(event)
    }
    Thumb { list: list }
    Words {
        id: foot
        visible: hero.visible && page.height > 420
        opacity: hero.opacity
        anchors.bottom: parent.bottom
        width: page.listWidth
        font.pixelSize: 11
        text: (page.now.whole === false ? qsTr("The kernel couldn't list all connections this time.") + " " : page.now.missed ? qsTr("Some short connections aren't in the totals.") + " " : "") + qsTr("The programs have the numbers of TCP. The kernel doesn't tell those of UDP, so the sum above can be higher.")
    }
    Column {
        visible: list.count === 0 && page.now.down !== undefined && hero.visible
        x: (page.listWidth - width) / 2
        y: Math.max(list.y + 40, parent.height * 0.6)
        spacing: 10
        Glyph { anchors.horizontalCenter: parent.horizontalCenter; size: 40; name: finder.text ? "search" : "swap-vert"; color: Theme.faint }
        Text { textFormat: Text.PlainText; anchors.horizontalCenter: parent.horizontalCenter; text: finder.text ? qsTr("Nothing found") : qsTr("No program is connected"); color: Theme.dim; font.pixelSize: 13 }
    }
    ProgramPanel {
        visible: page.reveal > 0
        enabled: page.opened !== ""
        opacity: page.reveal
        width: page.whole
        height: parent.height
        x: page.width - width + 40 * (1 - page.reveal)
        app: page.app
        onClosed: { page.desk.opened = ""; list.forceActiveFocus(); }
    }
}
