// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Window

Window {
    id: window
    required property var desk // Desk
    readonly property string page: desk.page
    readonly property var pages: [{ id: "traffic", name: qsTr("Traffic"), glyph: "swap-vert" }, { id: "ports", name: qsTr("Open ports"), glyph: "lock" }, { id: "devices", name: qsTr("Devices"), glyph: "devices" }, { id: "quality", name: qsTr("Connection"), glyph: "speed" }]
    readonly property bool filled: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property bool compact: width < 760 // the pages are at the top, without a side
    readonly property bool sheetOpen: [question, picker, namer].some(s => s.open)
    readonly property Item sight: page === "traffic" ? traffic.item : page === "ports" ? ports.item : page === "devices" ? devices.item : quality.item

    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    title: (pages.find(p => p.id === page)?.name ?? "") + " — Vitro Network"
    width: 1080
    height: 740
    minimumWidth: 380
    minimumHeight: 480
    visible: true

    function come(wanted) {
        visibility === Window.Minimized ? showNormal() : show();
        raise();
        requestActivate();
        if (pages.some(p => p.id === wanted))
            go(wanted);
    }
    function go(where) {
        if (where !== page) {
            desk.page = where;
            turn.restart();
        }
        Qt.callLater(rest);
    }
    function rest() { (sight?.home ?? stage).forceActiveFocus(); }
    function toast(text, glyph, action, run) { note.show(text, glyph, action, run); }
    function menu(all, at) { picker.show(all, -1, i => all[i].act(), at); }
    function pick(all, current, at, done) { picker.show(all, current, done, at); }
    function ask(title, text, answers, glyph) { question.ask(title, text, answers, glyph); }
    function copy(text) { desk.copy(text); toast(qsTr("Copied: %1").arg(text), "content-copy"); }
    function rename(device) { namer.begin(device); }

    Binding { target: window.desk; property: "watched"; value: eye.open }
    Connections {
        target: window.desk
        function onSaid(word) {
            window.toast(({ names: qsTr("The DNS server doesn't answer."), book: qsTr("The list of devices can't be written. Look at ~/.local/share/vitro-network."), service: qsTr("The service that watches the network doesn't start."), unsure: qsTr("This network has no router that answers, so it can't be recognized later. Nothing was kept.") })[word] ?? word, "error");
        }
    }
    Eye { id: eye; window: window }
    Frame { id: frame; window: window; radius: 12 }
    Component.onCompleted: Qt.callLater(rest)

    component Key: Shortcut { enabled: !window.sheetOpen }
    Shortcut { sequences: [StandardKey.Quit, StandardKey.Close]; onActivated: window.close() }
    Key { sequences: [StandardKey.Find]; onActivated: window.sight?.finder?.input.forceActiveFocus() }
    Key { sequence: "F5"; onActivated: window.sight?.start?.() }
    Repeater {
        model: window.pages
        Item { required property int index; required property var modelData; Key { sequence: "Ctrl+" + (index + 1); onActivated: window.go(modelData.id) } }
    }

    Rectangle {
        anchors.fill: parent
        radius: window.filled ? 0 : 12
        color: Theme.glass(frame.blur)
        border.width: window.filled ? 0 : 1
        border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.13) : Qt.rgba(0, 0, 0, 0.1)
    }
    Rectangle {
        visible: !window.compact
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: window.filled ? 0 : 1 }
        width: 199
        topLeftRadius: window.filled ? 0 : 11
        bottomLeftRadius: topLeftRadius
        color: Theme.side()
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.line }
    }
    MouseArea { // any empty spot moves the window
        anchors.fill: parent
        property point from
        onPressed: mouse => { from = Qt.point(mouse.x, mouse.y); }
        onPositionChanged: mouse => {
            if (pressed && Math.hypot(mouse.x - from.x, mouse.y - from.y) > 5)
                window.startSystemMove();
        }
        onDoubleClicked: mouse => {
            if (mouse.y < 48)
                window.filled ? window.showNormal() : window.showMaximized();
        }
    }
    Side { visible: !window.compact; enabled: !window.sheetOpen; width: 200; height: parent.height; app: window }

    Item {
        id: main
        enabled: !window.sheetOpen // or Tab would leave the sheet
        anchors { fill: parent; leftMargin: window.compact ? 12 : 216; rightMargin: window.compact ? 12 : 16; topMargin: 12; bottomMargin: window.compact ? 12 : 16 }
        Text { textFormat: Text.PlainText; x: window.compact ? 72 : 4; height: 30; verticalAlignment: Text.AlignVCenter; width: corner.x - x - 8; elide: Text.ElideRight; text: window.pages.find(p => p.id === window.page)?.name ?? ""; color: Theme.text; font { pixelSize: window.compact ? 15 : 19; weight: Font.DemiBold } }
        Row {
            id: corner
            anchors.right: parent.right
            spacing: 2
            Repeater {
                model: window.compact ? window.pages : []
                GlyphButton { required property var modelData; width: 30; height: 30; glyph: modelData.glyph; label: modelData.name; active: window.page === modelData.id; onClicked: window.go(modelData.id) }
            }
        }
        FocusScope {
            id: stage
            anchors { fill: parent; topMargin: 40 }
            transform: Translate { id: slide }
            ParallelAnimation {
                id: turn
                NumberAnimation { target: stage; property: "opacity"; from: 0.2; to: 1; duration: Theme.calm; easing.type: Easing.OutCubic }
                NumberAnimation { target: slide; property: "y"; from: 10; to: 0; duration: Theme.calm; easing.type: Easing.OutCubic }
            }
            component Place: Loader { // each page is made when it is first seen
                required property string kind
                property bool met: false
                readonly property bool on: window.page === kind
                onOnChanged: if (on) met = true
                Component.onCompleted: if (on) met = true
                anchors.fill: parent
                active: on || met
                visible: on
                enabled: on
            }
            Place { id: traffic; kind: "traffic"; sourceComponent: TrafficPage { app: window } }
            Place { id: ports; kind: "ports"; sourceComponent: PortsPage { app: window } }
            Place { id: devices; kind: "devices"; sourceComponent: DevicesPage { app: window } }
            Place { id: quality; kind: "quality"; sourceComponent: QualityPage { app: window } }
        }
    }
    WindowButtons { x: 18; y: 17.5; window: window }

    Toast { id: note; z: 60; lift: 18 }
    NameSheet { id: namer; app: window; z: 20 }
    AskSheet { id: question; app: window }
    Picker { id: picker; onClosed: window.rest() }

    Repeater { // the edges resize the window
        model: window.filled ? [] : [Qt.TopEdge, Qt.BottomEdge, Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge | Qt.LeftEdge, Qt.TopEdge | Qt.RightEdge, Qt.BottomEdge | Qt.LeftEdge, Qt.BottomEdge | Qt.RightEdge]
        MouseArea {
            required property int modelData
            readonly property bool atLeft: modelData & Qt.LeftEdge
            readonly property bool atRight: modelData & Qt.RightEdge
            readonly property bool atTop: modelData & Qt.TopEdge
            readonly property bool atBottom: modelData & Qt.BottomEdge
            readonly property bool corner: (atLeft || atRight) && (atTop || atBottom)
            readonly property int thick: corner ? 10 : 5
            x: atRight ? window.width - thick : atLeft ? 0 : 10
            y: atBottom ? window.height - thick : atTop ? 0 : 10
            width: atLeft || atRight ? thick : window.width - 20
            height: atTop || atBottom ? thick : window.height - 20
            cursorShape: !corner ? (atLeft || atRight ? Qt.SizeHorCursor : Qt.SizeVerCursor) : atLeft === atTop ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
            onPressed: window.startSystemResize(modelData)
        }
    }
}
