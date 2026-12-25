#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build the app and install it for the current user, or remove it. Without an option nothing is written outside of the home folder.
# The part that changes the rules of the kernel runs as root, so it is installed apart, where only root may write. Only that uses
# sudo. It turns nothing on: that is done in the window.
# usage: install.sh [--remove | --engine | --remove-engine]
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); build=$here/build
prefix=$HOME/.local; data=${XDG_DATA_HOME:-$prefix/share}; id=io.github.jvwaldrich0.VitroFirewall
desktop=$data/applications/$id.desktop; icon=$data/icons/hicolor/scalable/apps/$id.svg
bus=$data/dbus-1/services; unit=$data/systemd/user/vitro-firewall.service
engine=/usr/local/libexec/vitro-firewall; units=/usr/local/lib/systemd/system; policy=/usr/local/share/polkit-1/actions/$id.policy
allowed=/etc/dbus-1/system.d/$id.conf; started=/usr/local/share/dbus-1/system-services/$id.Engine.service; network=/etc/NetworkManager/dispatcher.d
ours=(vitro-firewall.service vitro-firewall-back.service vitro-firewall-back.timer vitro-firewall-engine.service)

refresh() { # the menu and the icons, where these tools exist
    { update-desktop-database -q "$data/applications" || true; kbuildsycoca6 || true; } > /dev/null 2>&1
    if [[ -f $data/icons/hicolor/icon-theme.cache ]]; then gtk-update-icon-cache -qtf "$data/icons/hicolor" 2> /dev/null || true; fi
}
compile() { # targets
    cmake -S "$here" -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" > /dev/null
    cmake --build "$build" -j"${JOBS:-$(nproc)}" --target "$@" > /dev/null
}

case ${1:-} in
--remove)
    systemctl --user disable --now vitro-firewall.service 2> /dev/null || true
    rm -f "$prefix/bin/vitro-firewall" "$prefix/bin/vitro-firewalld" "$desktop" "$icon" "$bus/$id.service" "$bus/$id.Window.service" "$unit"
    systemctl --user daemon-reload 2> /dev/null || true
    refresh
    echo "Removed."
    if [[ -e $engine ]]; then echo "The part that runs as root is still there, and the rules go on when they were turned on: ./install.sh --remove-engine takes them away"; fi
    exit ;;
--engine)
    compile vitro-firewall-engine
    sudo install -D -o root -g root -m755 "$build/vitro-firewall-engine" "$engine/vitro-firewall-engine"
    for one in "${ours[@]}"; do sudo install -D -o root -g root -m644 "$build/system/$one" "$units/$one"; done
    sudo install -D -o root -g root -m644 "$build/system/$id.policy" "$policy"
    sudo install -D -o root -g root -m644 "$build/system/$id.conf" "$allowed"
    sudo install -D -o root -g root -m644 "$build/system/$id.Engine.service" "$started"
    if [[ -d $network ]]; then # the rules follow the network
        sudo install -D -o root -g root -m755 "$build/system/90-vitro-firewall" "$network/90-vitro-firewall"
        sudo install -d -o root -g root -m755 "$network/pre-up.d"
        sudo ln -sfn ../90-vitro-firewall "$network/pre-up.d/90-vitro-firewall"
    fi
    sudo systemctl daemon-reload
    sudo systemctl stop vitro-firewall-engine.service # an older one that is still awake
    sudo systemctl reload dbus.service
    sudo systemctl enable -q vitro-firewall.service # it does nothing until something was confirmed
    echo "Installed. Nothing was turned on: open Vitro Firewall for that."
    echo "If the network is ever gone, from a text console (Ctrl+Alt+F3): sudo $engine/vitro-firewall-engine off"
    exit ;;
--remove-engine)
    if [[ -x $engine/vitro-firewall-engine ]]; then sudo "$engine/vitro-firewall-engine" off || true; fi
    sudo systemctl disable -q --now "${ours[0]}" "${ours[@]:2}" 2> /dev/null || true
    sudo rm -f "$engine/vitro-firewall-engine" "${ours[@]/#/$units/}" "$policy" "$allowed" "$started" "$network/90-vitro-firewall" "$network/pre-up.d/90-vitro-firewall"
    sudo rm -rf /etc/vitro-firewall /run/vitro-firewall
    if [[ -d $engine ]]; then sudo rmdir "$engine"; fi
    sudo systemctl daemon-reload
    sudo systemctl reload dbus.service
    if sudo nft list table inet vitro_firewall > /dev/null 2>&1; then
        echo "The rules are still loaded. Take them away with: sudo nft delete table inet vitro_firewall" >&2
        exit 1
    fi
    echo "Removed, with the rules."
    exit ;;
"") ;;
*)
    echo "usage: install.sh [--remove | --engine | --remove-engine]" >&2
    exit 2 ;;
esac

compile vitro-firewall vitro-firewalld
# install replaces the file instead of writing into it, so an open window goes on
install -Dm755 -t "$prefix/bin" "$build/vitro-firewall" "$build/vitro-firewalld"
install -Dm644 "$build/$id.desktop" "$desktop"
install -Dm644 -t "$bus" "$build/$id.service" "$build/$id.Window.service"
install -Dm644 "$build/vitro-firewall.service" "$unit"
install -Dm644 "$here/data/icon.svg" "$icon"
refresh
if systemctl --user daemon-reload 2> /dev/null; then
    systemctl --user enable -q vitro-firewall.service
    systemctl --user restart vitro-firewall.service
fi # without systemd it is the bus that starts it
echo "Installed. It is in the applications menu as Vitro Firewall."
if [[ ! -e $engine/vitro-firewall-engine ]]; then echo "Nothing protects yet. The part that runs as root: ./install.sh --engine (it asks for your password, and turns nothing on)"; fi
