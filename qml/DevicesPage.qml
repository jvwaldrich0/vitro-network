// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The devices of the network that this computer is in. Nothing is asked before the button is pressed.
Item {
    id: page
    required property var app
    readonly property var desk: app.desk
    readonly property Item home: list
    readonly property var here: desk.networks[desk.chosen] ?? null
    readonly property bool looking: desk.work === "devices"
    readonly property bool may: here !== null && here.refused === ""
    property string opened // the address of hardware of the open one
    readonly property bool wide: width > 560
    function come() {
        desk.readNetworks();
        desk.seen();
    }
    onVisibleChanged: if (visible) come()
    Component.onCompleted: come()
    Connections { target: page.app; function onActiveChanged() { if (page.app.active && page.visible && page.desk.work === "") page.come(); } }

    readonly property var refusals: ({ tunnel: qsTr("A VPN has no neighbours that could be found this way."), "public": qsTr("This network has public addresses, so its neighbours aren't yours to look for."), alone: qsTr("Its size leaves no room for a search.") })
    readonly property var troubles: ({ moved: qsTr("The network changed in the middle of it, so nothing was kept."), denied: qsTr("The system doesn't let programs ask for devices.") })

    function choose(at) {
        app.pick(desk.networks.map(n => ({ name: n.name + "  " + n.range + (n.hardware ? "" : "  · " + kind(n)), glyph: n.wifi ? "wifi" : n.hardware ? "lan" : "dns" })), desk.chosen, at, i => { opened = ""; desk.choose(i); });
    }
    function kind(n) { return ({ bridge: qsTr("containers or virtual machines"), veth: qsTr("container"), wireguard: "VPN", tun: "VPN" })[n.kind] ?? n.kind; }
    function start() {
        if (!may || desk.work !== "")
            return;
        if (here.mine)
            return desk.look(true);
        const doubt = (!here.hardware ? qsTr("This isn't the network of a cable or of Wi-Fi: %1.").arg(kind(here)) + "\n\n" : "") + (here.open ? qsTr("This Wi-Fi has no password, so it looks like a public one.") + "\n\n" : "");
        app.ask(qsTr("Is “%1” your network?").arg(here.name), doubt + qsTr("Looking for devices asks each address of the network whether somebody is there. In the network of somebody else, such as at work, in a hotel or a café, that may not be allowed. Only do it where you are the owner, or were told that you may."),
            [{ name: qsTr("Yes, it is mine"), note: qsTr("Remember it, with its devices"), glyph: "check", act: () => desk.look(true) }, { name: qsTr("Not mine, but I may"), note: qsTr("Only this time, and nothing is kept"), glyph: "history", act: () => desk.look(false) }], here.open || !here.hardware ? "warning" : "lan");
    }
    function toggleWatch() {
        if (here.watch)
            return desk.setWatch(false);
        app.ask(qsTr("Tell you about new devices?"), qsTr("A small service listens to the table of neighbours that Linux keeps anyway. It sends nothing. So it notices a new device when that one talks to this computer, or this computer to it, and never hears of one that keeps to itself. Looking for devices finds those.\n\nPhones hide their real address and change it now and then. Such ones are told at most once a day."), [{ name: qsTr("Tell me"), glyph: "notifications", act: () => desk.setWatch(true) }], "notifications");
    }
    function tryPorts(item) {
        app.ask(qsTr("Look for open ports of %1?").arg(Say.device(item)), qsTr("It tries to connect to the %1 most usual ports and hangs up at once, without sending anything. The device can note that in its log. Only do it with a device that is yours.").arg(desk.usual), [{ name: qsTr("Look"), glyph: "search", act: () => { opened = item.mac; desk.tryPorts(item.mac); } }], "lock");
    }
    function menu(item, at) {
        if (item.self)
            return app.menu([{ name: qsTr("Copy the address"), glyph: "content-copy", act: () => app.copy(item.ip) }, { name: qsTr("Its open ports"), glyph: "lock", act: () => app.go("ports") }], at);
        app.menu([{ name: qsTr("Look for open ports…"), glyph: "lock", off: !item.now || desk.work !== "", act: () => tryPorts(item) }, { name: qsTr("Give it a name…"), symbol: "F2", glyph: "edit", off: !here.mine, act: () => app.rename(item) }, { name: qsTr("Copy the address"), glyph: "content-copy", line: true, act: () => app.copy(item.ip) }, { name: qsTr("Copy the hardware address"), glyph: "content-copy", act: () => app.copy(item.mac) }], at);
    }
    Shortcut { sequence: "F2"; enabled: page.visible && !page.app.sheetOpen && list.currentIndex > 0 && page.here?.mine === true; onActivated: { const it = page.desk.devices.at(list.currentIndex); if (it.mac) page.app.rename(it); } }

    Card {
        id: hero
        width: parent.width
        Item {
            visible: page.here !== null
            width: parent.width
            height: Math.max(42, words.height)
            Rectangle { width: 42; height: 42; radius: 14; color: Qt.alpha(Theme.accent, 0.2); Glyph { anchors.centerIn: parent; size: 22; name: page.here?.wifi ? "wifi" : page.here?.hardware === false ? "dns" : "lan"; color: Theme.accent } }
            Column {
                id: words
                x: 56
                width: parent.width - 56 - (page.wide ? action.width + 12 : 0)
                spacing: 3
                Row {
                    width: parent.width
                    spacing: 8
                    Text { width: Math.min(implicitWidth, parent.width - (other.visible ? other.width + 8 : 0)); elide: Text.ElideRight; text: page.here?.name ?? ""; textFormat: Text.PlainText; color: Theme.text; font { pixelSize: 16; weight: Font.DemiBold } }
                    Chip { id: other; visible: page.desk.networks.length > 1; implicitHeight: 22; enabled: page.desk.work === ""; text: qsTr("Another…"); onClicked: page.choose(mapToItem(null, 0, height + 4)) }
                }
                Words { text: !page.here ? "" : [page.here.interface, page.here.range, page.here.gateway ? qsTr("router %1").arg(page.here.gateway) : ""].filter(t => t).join("  ·  ") }
                Words { visible: text !== ""; color: page.here?.refused ? Theme.warning : Theme.dim; text: !page.here ? "" : page.here.refused ? page.refusals[page.here.refused] : page.here.cut ? qsTr("The network is big: only the %1 addresses around yours are asked.").arg(page.here.count) : "" }
            }
            PillButton { id: action; visible: page.wide && page.may; anchors.right: parent.right; primary: !page.looking; enabled: page.looking || page.desk.work === ""; glyph: page.looking ? "stop-circle" : "search"; text: page.looking ? qsTr("Stop") : qsTr("Look for devices"); onClicked: page.looking ? page.desk.stop() : page.start() }
        }
        PillButton { visible: !page.wide && page.may; primary: !page.looking; enabled: page.looking || page.desk.work === ""; glyph: page.looking ? "stop-circle" : "search"; text: page.looking ? qsTr("Stop") : qsTr("Look for devices"); onClicked: page.looking ? page.desk.stop() : page.start() }
        Meter { visible: page.looking; width: parent.width; part: page.desk.progress }
        Words { visible: page.desk.broken; color: Theme.danger; text: qsTr("The list of your networks can't be read, so nothing is kept: ~/.local/share/vitro-network/networks.json") }
        Rectangle { visible: page.here?.mine === true; width: parent.width; height: 1; color: Theme.line }
        Line {
            visible: page.here?.mine === true
            text: qsTr("Tell me when a new device appears")
            note: qsTr("only from what reaches this computer: nothing is sent")
            Chip { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Forget this network…"); onClicked: page.app.ask(qsTr("Forget “%1”?").arg(page.here.name), qsTr("Its devices, the names that you gave them and when they were seen are deleted here. Nothing changes in the network."), [{ name: qsTr("Forget it"), glyph: "delete", danger: true, act: () => { if (page.here.watch) page.desk.setWatch(false); page.opened = ""; page.desk.forget(); } }], "delete") }
            Toggle { anchors.verticalCenter: parent.verticalCenter; label: qsTr("Tell me when a new device appears"); on: page.here?.watch === true; onToggled: page.toggleWatch() }
        }
        Row {
            visible: page.desk.known && page.here === null
            width: parent.width
            spacing: 12
            Glyph { size: 24; name: "lan"; color: Theme.dim }
            Column {
                width: parent.width - 36
                spacing: 6
                Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap; text: page.desk.networks.length ? qsTr("No cable or Wi-Fi is connected") : qsTr("This computer isn't in a network"); color: Theme.text; font { pixelSize: 14; weight: Font.DemiBold } }
                Chip { visible: page.desk.networks.length > 0; text: qsTr("Choose another network…"); onClicked: page.choose(mapToItem(null, 0, height + 4)) }
            }
        }
    }
    Words {
        id: result
        y: hero.height + 12
        x: 6
        width: parent.width - 12
        visible: text !== ""
        color: page.troubles[page.desk.found.trouble] ? Theme.warning : Theme.dim
        text: page.looking ? qsTr("Asking %1 addresses who is there…").arg(page.here?.count ?? 0) : page.desk.found.at === undefined ? (list.count ? qsTr("From earlier. Look again to see who is there now.") : "") : (page.troubles[page.desk.found.trouble] ?? qsTr("%n device(s) there", "", Math.max(0, page.here ? count() : 0)) + ", " + page.desk.when(page.desk.found.at) + (page.desk.found.trouble === "stopped" ? ". " + qsTr("It was stopped before the end.") : ""))
        function count() { page.desk.devices.count; let n = 0; for (let i = 1; i < page.desk.devices.count; ++i) n += page.desk.devices.at(i).now ? 1 : 0; return n; }
    }
    ListView {
        id: list
        anchors { fill: parent; topMargin: result.visible ? result.y + result.height + 8 : result.y }
        model: page.desk.devices
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        acceptedButtons: Qt.NoButton
        activeFocusOnTab: true
        highlightMoveDuration: 0
        currentIndex: -1
        spacing: 2
        bottomMargin: 10
        Keys.onReturnPressed: { const it = page.desk.devices.at(currentIndex); if (it.key && !it.self) page.opened = page.opened === it.mac ? "" : it.mac; }
        Keys.onMenuPressed: if (currentItem) page.menu(page.desk.devices.at(currentIndex), currentItem.mapToItem(null, 60, 36))
        Keys.onEscapePressed: page.opened = ""
        delegate: Rectangle {
            id: row
            required property var item
            required property int index
            readonly property bool on: item.mac !== "" && page.opened === item.mac
            readonly property var ports: page.desk.ports[item.mac]
            width: list.width
            height: 48 + (more.item ? more.item.height + 10 : 0)
            Behavior on height { NumberAnimation { duration: Theme.quick; easing.type: Easing.OutCubic } }
            radius: 13
            clip: true
            color: on ? Theme.card : area.containsMouse ? Theme.hover : "transparent"
            border.width: ListView.isCurrentItem && list.activeFocus ? 2 : on ? 1 : 0
            border.color: ListView.isCurrentItem && list.activeFocus ? Theme.accent : Theme.edge
            Accessible.role: Accessible.ListItem
            Accessible.name: Say.device(item) + ", " + item.ip
            Accessible.onPressAction: if (!item.self) page.opened = on ? "" : item.mac
            MouseArea {
                id: area
                width: parent.width
                height: 48
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: mouse => {
                    list.currentIndex = row.index;
                    list.forceActiveFocus();
                    if (mouse.button === Qt.RightButton || row.item.self)
                        page.menu(row.item, mapToItem(null, mouse.x, mouse.y));
                    else
                        page.opened = row.on ? "" : row.item.mac;
                }
            }
            Item {
                width: parent.width
                height: 48
                opacity: row.item.now ? 1 : 0.55
                Glyph { id: mark; x: 12; anchors.verticalCenter: parent.verticalCenter; size: 20; name: row.item.self ? "laptop-mac" : row.item.router ? "lan" : row.item.shuffled ? "smartphone" : "devices"; color: row.item.router || row.item.self ? Theme.accent : Theme.dim }
                Column {
                    anchors { left: mark.right; leftMargin: 12; right: facts.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    spacing: 1
                    Row {
                        width: parent.width
                        spacing: 7
                        Text { width: Math.min(implicitWidth, parent.width - (fresh.visible ? fresh.width + 7 : 0)); elide: Text.ElideRight; text: Say.device(row.item); textFormat: Text.PlainText; color: Theme.text; font { pixelSize: 13; weight: Font.Medium } }
                        Rectangle { id: fresh; visible: row.item.new === true; anchors.verticalCenter: parent.verticalCenter; width: tag.width + 12; height: 16; radius: 8; color: Theme.accent; Text { id: tag; textFormat: Text.PlainText; anchors.centerIn: parent; text: qsTr("New"); color: "#ffffff"; font { pixelSize: 10; weight: Font.DemiBold } } }
                    }
                    Text { visible: text !== ""; width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: 11; text: [row.item.self && row.item.given === "" ? row.item.host : row.item.router && (row.item.given || row.item.host) ? qsTr("Router") : "", row.item.given && row.item.host ? row.item.host : "", row.item.maker && Say.device(row.item) !== row.item.maker ? row.item.maker : "", row.item.shuffled && (row.item.given || row.item.host) ? qsTr("hidden address") : ""].filter(t => t).join("  ·  ") }
                }
                Column {
                    id: facts
                    anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    spacing: 1
                    Text { anchors.right: parent.right; text: row.item.ip; textFormat: Text.PlainText; color: Theme.text; font { pixelSize: 12; features: ({ "tnum": 1 }) } }
                    Text { textFormat: Text.PlainText; visible: text !== ""; anchors.right: parent.right; text: row.item.self ? "" : !row.item.now ? qsTr("seen %1").arg(page.desk.when(row.item.last)) : row.item.delay >= 0 ? Say.ms(row.item.delay) : qsTr("doesn't answer a ping"); color: Theme.dim; font { pixelSize: 11; features: ({ "tnum": 1 }) } }
                }
            }
            Loader {
                id: more
                active: row.on
                x: 44
                y: 48
                width: parent.width - 56
                sourceComponent: Column {
                    width: more.width
                    spacing: 6
                    component Fact: Row {
                        property string name
                        property string value
                        visible: value !== ""
                        width: parent.width
                        spacing: 10
                        Text { textFormat: Text.PlainText; width: Math.min(130, parent.width * 0.4); elide: Text.ElideRight; text: parent.name; color: Theme.dim; font.pixelSize: 12 }
                        Text { width: parent.width - x; wrapMode: Text.Wrap; text: parent.value; textFormat: Text.PlainText; color: Theme.text; font { pixelSize: 12; features: ({ "tnum": 1 }) } }
                    }
                    Fact { name: qsTr("Calls itself"); value: row.item.host }
                    Fact { name: qsTr("Maker"); value: row.item.maker || (row.item.shuffled ? qsTr("not told: the address was made up by the device") : qsTr("not in the list")) }
                    Fact { name: qsTr("Hardware address"); value: row.item.mac }
                    Fact { name: qsTr("Other addresses"); value: row.item.ips.slice(1, 9).join("\n") }
                    Fact { name: qsTr("First seen"); value: row.item.first ? page.desk.when(row.item.first) : "" }
                    Fact { visible: row.ports !== undefined; name: qsTr("Open ports"); value: !row.ports ? "" : row.ports.trouble === "gone" ? qsTr("The device isn't at this address any more.") : row.ports.trouble === "moved" ? page.troubles.moved : (row.ports.open.length ? row.ports.open.map(p => p.port + (p.service ? "  " + p.service : "")).join("\n") : qsTr("none of the %1 usual ones").arg(row.ports.tried)) + (row.ports.silent ? "\n" + qsTr("%n didn't answer: a firewall may hide them", "", row.ports.silent) : "") }
                    Meter { visible: page.desk.work === "ports"; width: parent.width; part: page.desk.progress }
                    Flow {
                        width: parent.width
                        spacing: 8
                        Chip { visible: page.desk.work === "ports"; glyph: "stop-circle"; text: qsTr("Stop"); onClicked: page.desk.stop() }
                        Chip { visible: row.item.now && page.desk.work === ""; glyph: "lock"; text: qsTr("Look for open ports…"); onClicked: page.tryPorts(row.item) }
                        Chip { visible: page.here?.mine === true; glyph: "edit"; text: qsTr("Give it a name…"); onClicked: page.app.rename(row.item) }
                    }
                }
            }
        }
    }
    Thumb { list: list }
    Column {
        visible: list.count === 0 && !page.looking && page.may
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(list.y + 30, parent.height * 0.45)
        width: Math.min(340, parent.width - 30)
        spacing: 12
        Glyph { anchors.horizontalCenter: parent.horizontalCenter; size: 42; name: "devices"; color: Theme.faint }
        Words { horizontalAlignment: Text.AlignHCenter; font.pixelSize: 13; text: page.desk.found.at === undefined ? qsTr("Nothing was asked yet. The network is only looked through when you press the button.") : qsTr("No other device answered.") }
    }
}
