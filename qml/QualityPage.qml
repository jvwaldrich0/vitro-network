// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// How good the way to the router and to the internet is. Measured once, when it is asked for.
Page {
    id: page
    required property var app
    readonly property var desk: app.desk
    readonly property var q: desk.quality
    readonly property bool busy: desk.work === "quality"
    readonly property bool done: q.at !== undefined && !q.trouble
    readonly property Item home: button
    function start() { if (desk.work === "") desk.measure(); }
    function lost(p) { return p.sent ? 100 * (p.sent - p.came) / p.sent : 0; }
    function grade(p, good, fair) { return !p.came ? 2 : lost(p) >= 5 || p.middle >= fair ? 2 : lost(p) > 0 || p.middle >= good || p.jitter >= good ? 1 : 0; }
    readonly property int near: !done || !q.gateway.sent ? -1 : grade(q.gateway, 15, 60)
    readonly property int far: !done ? -1 : grade(q.world, 60, 180)
    readonly property int names: !done || !q.asked ? -1 : !q.answered ? 2 : q.answered < q.asked || q.firstName >= 200 ? 1 : 0
    readonly property int worst: Math.max(near, far, names)
    function tint(g) { return g < 0 ? Theme.accent : g === 0 ? Theme.good : g === 1 ? Theme.warning : Theme.danger; }
    // the first place where it goes wrong is what is to blame
    readonly property string verdict: q.trouble === "offline" ? qsTr("No way out") : q.trouble === "denied" ? qsTr("It can't be measured") : !done ? qsTr("How good is the connection?") : far === 2 && !q.world.came && !q.answered ? (q.gateway.came ? qsTr("The router answers, the internet doesn't") : qsTr("Nothing answers")) : names === 2 ? qsTr("Names can't be found") : worst === 0 ? qsTr("Everything is fine") : near === worst ? qsTr("The way to the router is the weak part") : far === worst ? qsTr("The internet connection is the weak part") : qsTr("The DNS server is slow")
    readonly property string advice: q.trouble === "offline" ? qsTr("This computer has no router to send anything to.") : q.trouble === "denied" ? qsTr("The system doesn't let programs send a ping (net.ipv4.ping_group_range).") : !done ? qsTr("Twenty pings to your router and twenty to 1.1.1.1, a public server of Cloudflare, and five questions for the name one.one.one.one to your DNS server. It takes about five seconds, and nothing is sent before you press the button.") : names === 2 && far < 2 ? qsTr("The internet can be reached, but the DNS server doesn't answer. Pages won't open until it does, or another one is set.") : worst === 0 ? qsTr("No packet was lost, and the answers come fast.") : near === worst ? qsTr("With Wi-Fi, go closer to the router or try a cable. Some routers answer a ping only when they have nothing better to do.") : far === worst ? qsTr("The network at home is good up to the router. What comes after it is up to the provider, or somebody is using all of the speed. A firewall can also hold pings back.") : qsTr("Each new page waits for it. Another DNS server can be faster.")

    Card {
        tint: page.done ? Qt.alpha(page.tint(page.worst), 0.35) : Theme.edge
        Row {
            width: parent.width
            spacing: 14
            Rectangle { width: 48; height: 48; radius: 16; color: Qt.alpha(page.tint(page.q.trouble ? 2 : page.worst), 0.2); Glyph { anchors.centerIn: parent; size: 25; name: page.q.trouble || page.worst === 2 ? "error" : page.worst === 1 ? "warning" : page.worst === 0 ? "check-circle" : "speed"; color: page.tint(page.q.trouble ? 2 : page.worst) } }
            Column {
                width: parent.width - 62
                spacing: 4
                Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap; text: page.verdict; color: Theme.text; font { pixelSize: 18; weight: Font.DemiBold } }
                Words { font.pixelSize: 13; text: page.advice }
            }
        }
        Meter { visible: page.busy; width: parent.width; part: page.desk.progress }
        Item {
            width: parent.width
            height: button.height
            PillButton { id: button; primary: !page.busy; enabled: page.busy || page.desk.work === ""; glyph: page.busy ? "stop-circle" : "speed"; text: page.busy ? qsTr("Stop") : page.done ? qsTr("Measure again") : qsTr("Measure"); onClicked: page.busy ? page.desk.stop() : page.start() }
            Words { visible: page.q.at !== undefined && !page.busy; anchors { right: parent.right; verticalCenter: parent.verticalCenter } width: parent.width - button.width - 12; horizontalAlignment: Text.AlignRight; text: page.q.at ? page.desk.when(page.q.at) : "" }
        }
    }
    component Way: Card {
        id: way
        property string glyph
        property var p: ({})
        property int grade: -1
        Item {
            width: parent.width
            height: 26
            Glyph { anchors.verticalCenter: parent.verticalCenter; size: 18; name: way.glyph; color: page.tint(way.grade) }
            Text { anchors { left: parent.left; leftMargin: 28; right: big.left; rightMargin: 8; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: way.p.ip ?? ""; textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: 12 }
            Text { id: big; textFormat: Text.PlainText; anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: way.p.came ? Say.ms(way.p.middle) : qsTr("no answer"); color: Theme.text; font { pixelSize: 18; weight: Font.DemiBold; features: ({ "tnum": 1 }) } }
        }
        Words { visible: !!way.p.sent; text: qsTr("%1 of %2 came back").arg(way.p.came).arg(way.p.sent) + (way.p.came < way.p.sent ? "  ·  " + qsTr("%1% lost").arg(Say.number(page.lost(way.p))) : "") + (way.p.came ? "\n" + qsTr("from %1 to %2, changing by %3 on average").arg(Say.ms(way.p.least)).arg(Say.ms(way.p.most)).arg(Say.ms(way.p.jitter)) : "") }
    }
    Grid {
        visible: page.done
        width: parent.width
        columns: width > 560 ? 2 : 1
        spacing: 12
        readonly property real one: (width - (columns - 1) * 12) / columns
        Way { visible: !!page.q.gateway?.sent; width: parent.one; title: qsTr("To the router"); glyph: "lan"; p: page.q.gateway ?? ({}); grade: page.near }
        Way { width: parent.one; title: qsTr("To the internet"); glyph: "public"; p: page.q.world ?? ({}); grade: page.far }
        Card {
            width: parent.one
            title: qsTr("Finding names (DNS)")
            Item {
                width: parent.width
                height: 26
                Glyph { anchors.verticalCenter: parent.verticalCenter; size: 18; name: "dns"; color: page.tint(page.names) }
                Text { x: 28; anchors.verticalCenter: parent.verticalCenter; text: page.q.server || qsTr("no DNS server is set"); textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: 12 }
                Text { textFormat: Text.PlainText; anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: page.q.answered ? Say.ms(page.q.firstName) : qsTr("no answer"); color: Theme.text; font { pixelSize: 18; weight: Font.DemiBold; features: ({ "tnum": 1 }) } }
            }
            Words { visible: page.q.asked > 0; text: qsTr("%1 of %2 questions were answered").arg(page.q.answered).arg(page.q.asked) + (page.q.answered > 1 ? "\n" + qsTr("the first took %1, the middle one %2").arg(Say.ms(page.q.firstName)).arg(Say.ms(page.q.name)) : "") + (page.q.local ? "\n" + qsTr("It is a program of this computer that remembers answers and asks others.") : "") }
        }
    }
}
