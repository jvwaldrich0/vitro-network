// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The icon of an app, or a drawing for what has none.
Item {
    id: picture
    property string icon
    property string glyph: "settings"
    property real size: 22
    implicitWidth: size
    implicitHeight: size
    Image {
        anchors.fill: parent
        visible: picture.icon !== ""
        source: picture.icon ? "image://icon/" + picture.icon : ""
        sourceSize: Qt.size(Math.ceil(picture.size * Screen.devicePixelRatio), Math.ceil(picture.size * Screen.devicePixelRatio))
        smooth: true
    }
    Glyph { anchors.centerIn: parent; visible: picture.icon === ""; name: picture.glyph; size: picture.size * 0.78; color: Theme.dim }
}
