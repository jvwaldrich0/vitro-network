// SPDX-License-Identifier: GPL-3.0-or-later
pragma Singleton
import QtQuick

// Numbers in words, as they are written where the user lives.
QtObject {
    function number(value, digits) { return Number(value || 0).toLocaleString(Qt.locale(), "f", digits ?? 0); }
    function bytes(value) { // thousands, as networks are sold
        const units = [qsTr("B"), "kB", "MB", "GB", "TB", "PB"];
        let i = 0, v = Math.max(0, value || 0);
        for (; v >= 999.5 && i < 5; ++i)
            v /= 1000;
        return number(v, i > 0 && v < 99.95 ? 1 : 0) + " " + units[i];
    }
    function rate(value) { return qsTr("%1/s").arg(bytes(value < 1 ? 0 : value)); }
    function quiet(value) { return value < 1 ? "" : rate(value); } // a list full of zeros is hard to read
    function ms(value) { return value < 0 ? "–" : qsTr("%1 ms").arg(number(value, value < 9.95 ? 1 : 0)); }
    function age(seconds) { // the two biggest parts
        const d = Math.floor(seconds / 86400), h = Math.floor(seconds / 3600) % 24, m = Math.floor(seconds / 60) % 60;
        if (d)
            return qsTr("%1 d %2 h").arg(d).arg(h);
        if (h)
            return qsTr("%1 h %2 min").arg(h).arg(m);
        return m ? qsTr("%1 min").arg(m) : qsTr("%1 s").arg(Math.floor(seconds));
    }
    // A program that can't be seen is told by whose it is
    function program(item) {
        const key = item.key === undefined || item.program !== undefined ? item.program ?? "" : item.key;
        return key === "gone:" ? qsTr("Already ended") : key.startsWith("mine:") ? qsTr("Yours, but hidden") : key.startsWith("user:") ? (item.name === "root" ? qsTr("System (root)") : qsTr("System (%1)").arg(item.name)) : item.name ?? "";
    }
    function device(item) { return item.given || (item.self ? qsTr("This computer") : item.host || (item.router ? qsTr("Router") : item.maker || (item.shuffled ? qsTr("Phone or computer with a hidden address") : qsTr("Unknown device")))); }
}
