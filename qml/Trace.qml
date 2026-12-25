// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// A graph that tells the number under the mouse.
Item {
    id: trace
    property var values: []
    property var others: []
    property alias most: graph.most
    property alias least: graph.least
    property alias tint: graph.tint
    property alias other: graph.other
    property var say: v => Say.rate(v)
    property int interval: 1 // seconds between two numbers
    implicitHeight: 54
    Graph {
        id: graph
        anchors.fill: parent
        values: trace.values ?? []
        others: trace.others ?? []
        grid: Theme.dark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.06)
        other: Theme.faint
        pointed: mouse.hovered ? Math.round((width - mouse.point.position.x) / width * 59) : -1 // a number of its own: reading span of the graph would be a loop
    }
    HoverHandler { id: mouse }
    Rectangle {
        readonly property var value: graph.pointed >= 0 ? trace.values[trace.values.length - 1 - graph.pointed] : undefined
        readonly property var other: graph.pointed >= 0 ? trace.others[trace.others.length - 1 - graph.pointed] : undefined
        visible: value !== undefined && !isNaN(value)
        x: Math.max(0, Math.min(parent.width - width, mouse.point.position.x - width / 2))
        y: -height - 2
        z: 5
        width: words.implicitWidth + 16
        height: 22
        radius: 8
        color: Theme.dark ? "#0b0b0d" : "#2c2c30"
        border.color: Qt.rgba(1, 1, 1, 0.12)
        Text {
            id: words
            textFormat: Text.PlainText
            anchors.centerIn: parent
            text: !parent.visible ? "" : trace.say(parent.value) + (parent.other !== undefined && !isNaN(parent.other) ? "  ·  " + trace.say(parent.other) : "") + "  ·  " + (graph.pointed ? qsTr("%1 ago").arg(Say.age(graph.pointed * trace.interval)) : qsTr("now"))
            color: "#f5f5f7"
            font.pixelSize: 11
            font.features: ({ "tnum": 1 })
        }
    }
}
