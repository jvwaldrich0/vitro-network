#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build the app and install it for the current user, or remove it.
# Nothing is written outside of the home directory. The service that watches for new devices is installed, but not turned on.
# usage: install.sh [--remove]
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); build=$here/build
prefix=$HOME/.local; data=${XDG_DATA_HOME:-$prefix/share}; id=io.github.jvwaldrich0.VitroNetwork
desktop=$data/applications/$id.desktop; icon=$data/icons/hicolor/scalable/apps/$id.svg
bus=$data/dbus-1/services; units=$data/systemd/user

refresh() { # the menu and the icons, where these tools exist
    { update-desktop-database -q "$data/applications" || true; kbuildsycoca6 || true; } > /dev/null 2>&1
    if [[ -f $data/icons/hicolor/icon-theme.cache ]]; then gtk-update-icon-cache -qtf "$data/icons/hicolor" 2> /dev/null || true; fi
}

case ${1:-} in
--remove)
    systemctl --user disable --now vitro-network.service 2> /dev/null || true
    rm -f "$prefix/bin/vitro-network" "$prefix/bin/vitro-networkd" "$desktop" "$icon" "$bus/$id.Window.service" "$units/vitro-network.service"
    systemctl --user daemon-reload 2> /dev/null || true
    refresh
    echo "Removed. The list of your networks and devices stays in $data/vitro-network."
    exit ;;
"") ;;
*)
    echo "usage: install.sh [--remove]" >&2
    exit 2 ;;
esac

cmake -S "$here" -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" > /dev/null
cmake --build "$build" -j"${JOBS:-$(nproc)}" --target vitro-network vitro-networkd > /dev/null
# install replaces the file instead of writing into it, so an open window goes on
install -Dm755 -t "$prefix/bin" "$build/vitro-network" "$build/vitro-networkd"
install -Dm644 "$build/$id.desktop" "$desktop"
install -Dm644 -t "$bus" "$build/$id.Window.service"
install -Dm644 -t "$units" "$build/vitro-network.service"
install -Dm644 "$here/data/icon.svg" "$icon"
refresh
if systemctl --user daemon-reload 2> /dev/null; then
    systemctl --user try-restart vitro-network.service || true # only when you turned it on before
fi
echo "Installed. It is in the applications menu as Vitro Network. It asks nothing of your network before you press a button there."
