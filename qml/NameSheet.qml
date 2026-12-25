// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

Sheet {
    id: sheet
    required property var app
    property var device: ({})
    title: qsTr("What is this device called?")
    subtitle: [device.host, device.maker, device.ip].filter(t => t).join("  ·  ")
    glyph: "edit"
    first: box.input
    cardWidth: 420
    light: true
    function begin(item) { device = item; box.text = item.given || item.host || ""; open = true; }
    function save() { app.desk.rename(device.mac, box.text); open = false; app.rest(); }
    onDismissed: app.rest()
    onAccepted: save()
    TextBox { id: box; width: parent.width; atRight: false; hint: qsTr("Kitchen speaker"); input.maximumLength: 60; onAccepted: sheet.save() }
    buttons: [
        PillButton { primary: true; text: qsTr("Save"); onClicked: sheet.save() },
        PillButton { text: qsTr("Cancel"); onClicked: sheet.dismiss() }
    ]
}
