<div align="center">

<img src="data/icon.svg" alt="" width="96">

# Waldrich Firewall

**Decide who in the network gets to your computer, without the fear of locking yourself out. For KDE Plasma 6, in dark and light glass.**

![KDE Plasma 6](https://img.shields.io/badge/KDE_Plasma-6-1D99F3?logo=kde&logoColor=white)
![Qt 6](https://img.shields.io/badge/Qt-6-41CD52?logo=qt&logoColor=white)
[![GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-green)](LICENSE)

<img src="docs/dark.webp" alt="The firewall is on: the network you are in is a home network, and four programs can be reached, in dark glass" width="860">
<img src="docs/light.webp" alt="The programs that wait for connections, those that can be reached and those that are kept out, in light glass" width="860">

</div>

Made to sit next to [Vitro](https://github.com/jvwaldrich0/vitro). It works with any Plasma theme, and follows your colors and accent. The computer in the pictures is invented.

- **[On trial first](#on-trial-first)**: every change goes back by itself after 20 seconds, unless you say that it works.
- **[Home and public](#home-and-public)**: your phone finds the computer at home, and nobody finds it in the café.
- **[Who gets in](#who-gets-in)**: the programs that listen now, and whether the network reaches them.
- **[Rules in words](#rules)**: SSH, Samba, Jellyfin, or a port. From anywhere, the local network or one address.
- **[It leaves the others alone](#others)**: one table of its own in nftables. Docker, Podman and libvirt go on as they are.
- **Off until you turn it on**, and it only says "protecting" when the rules are in the kernel.

## On trial first

A firewall can cut off the person who sets it up. Here every change is tried for 20 seconds, with a countdown. Without your answer, what was there before comes back.

That doesn't depend on the window. A timer of systemd is started before the rules change, and it is the timer that brings them back: also when the window, your session or the part that runs as root dies. A change on trial is never written to the disk, so after a restart or a power cut you have what you confirmed last.

Before a change the window tells you what you would lose: somebody connected by SSH, your phone with KDE Connect, the programs that nobody would reach any more.

And if the network is gone all the same, from a text console (`Ctrl+Alt+F3`):

```sh
sudo /usr/local/libexec/waldrich-firewall/waldrich-firewall-engine off
```

## Home and public

Each network of NetworkManager is either a home network or a public one. A network that you never said anything about is public, where nothing gets in unless a rule says so. The rules change with the network, before the computer has an address in it.

## Who gets in

*Programs* shows what listens on this computer, on which port, and who gets to it with the rules in force: everybody, the local network, some addresses, or only this computer. Let a program in, or keep it out, right there.

If you like, a notice tells you who was kept out: the port, the address, and the program that waits there. A scan of all your ports is one notice, not thousands. From it you can let that one in, on trial. Notices are off until you turn them on.

## Rules

From the start your rules let in KDE Connect and [Waldrich Connect](https://github.com/jvwaldrich0/waldrich-connect), the finding of devices (mDNS) and ping, all from the local network at home. Everything else from outside is closed, and everything you begin is open. Blocking counts more than letting in, whatever the order. A rule is about new connections: one that already stands may go on until it ends.

A rule is about a known service or a port or range, TCP and UDP, IPv4 and IPv6, in or out. What always works, because the network needs it: connections that you began, neighbours and routers of IPv6, error messages, and DHCP.

You can also close the way out, and let out only what you choose. The rules can be saved to a file and read again.

## Others

- **Containers and virtual machines**: what is forwarded isn't filtered. **Ports that Docker publishes don't go through these rules**, as with any firewall that leaves Docker alone. The window lists them. To keep one to your computer, publish it as `127.0.0.1:8080:80`.
- **Another firewall**: ufw, firewalld or any other table that drops what comes in is recognised and named. What one of them keeps out stays out, whatever the other lets in, so use only one.
- **Never** a `flush ruleset`, and nothing in `/etc/nftables.conf` or `/etc/iptables`.

## What it doesn't do

- **Block one program.** nftables knows users and control groups, not programs. A program leaves its group with one command, starts another one, or asks a service to connect for it. A switch that promises that and doesn't hold is worse than none. What you can do is block a port or an address on its way out.
- What Gufw has and isn't here: slowing down who tries too often (`limit`), a rule for one network card, answering "refused" to who comes in, and its log as a list.
- Filter between containers, share a connection, or be the firewall of a router.
- Stop somebody who is already in: a program that you run may do what you may do.

## How it is made

| | Runs as | Does |
|---|---|---|
| Window | you | Shows, asks. Never runs as root |
| Service | you | The notices, and the switch in [Waldrich Island](https://github.com/jvwaldrich0/waldrich-island) |
| Engine | root, for some seconds | Five calls over D-Bus. It checks everything again, asks polkit for the password of an administrator for each change, writes the text of the rules itself, and ends |

Nothing free, no name and no path from the window gets to nftables: only numbers, checked addresses and services of a fixed list. Other users of the computer see whether the firewall is on, and no more. The rules are in `/etc/waldrich-firewall`, for root only.

A damaged or changed file of rules doesn't leave you bare or without a network: the way in is closed, the way out open, the unit of systemd fails, and the window says so.

The window opens in about 0.13 s and has 24 MB of its own. The service that waits has about 1 MB of its own and doesn't wake up. The engine runs only while somebody asks it something, or while notices are on. (Measured with software drawing on a virtual screen; the kernel does the filtering.)

## Install

You need Qt 6.9 or later, KWindowSystem 6, KConfig 6, nftables, jansson, systemd, polkit, NetworkManager, CMake and a C++20 compiler. On Arch Linux:

```sh
sudo pacman -S --needed base-devel git cmake qt6-declarative qt6-svg qt6-tools kwindowsystem kconfig nftables jansson
git clone https://github.com/jvwaldrich0/waldrich-firewall
cd waldrich-firewall
./install.sh
./install.sh --engine   # the part that runs as root; asks for your password, and turns nothing on
```

The first installs for your user only, in `~/.local`. Without the second you see the programs that listen, and nothing is protected. `./install.sh --remove-engine` takes the rules, the units and everything of root away, and `./install.sh --remove` the rest.

```sh
waldrich-firewall                         # the window
waldrich-firewall --page programs         # or firewall, rules, options
sudo /usr/local/libexec/waldrich-firewall/waldrich-firewall-engine status
sudo systemctl stop waldrich-firewall     # no rules until the computer starts again
sudo nft list table inet waldrich_firewall
```

## Keyboard

| Keys | |
|---|---|
| `Ctrl+1` to `Ctrl+4` | Firewall, rules, programs, options |
| `Ctrl+N` | New rule |
| `Ctrl+S` | Apply the changes, on trial |
| `Ctrl+F` | Search the programs |
| `Tab`, arrows, `Enter` | Go through a page, open |
| `F5` | Look again |
| `Escape` | Close, back |

## Status

Early, and developed on one machine: Arch Linux, Plasma 6.7, Qt 6.12, nftables 1.1. **It hasn't protected a real computer yet**, so turn it on when you sit in front of it, not from far away.

- The rules were tried with real connections between two network namespaces, TCP and UDP, IPv4 and IPv6.
- In a virtual machine with the real systemd, polkit, NetworkManager, OpenSSH, Docker and libvirt: turning on, changing, turning off and removing left the rules of Docker and libvirt byte for byte as they were. During a trial the engine was killed, hung, the session ended, the computer suspended, restarted, and the power cut. What was confirmed came back each time.
- Suspend in the middle of a trial: the seconds that were left go on after it wakes up, but it can't be confirmed any more.
- The tests take each protection out on purpose, to see that they notice, and run in three locales and with the address and undefined behaviour checks of the compiler.
- Checked on X11 and Wayland (KWin), in virtual screens.
- WireGuard: when the other side begins to speak after a long silence, the router and the firewall have forgotten the connection. Use `PersistentKeepalive`, or let the port in.
- Not tried: a real VPN, a real phone with KDE Connect, Wi-Fi hardware, Podman, LXC and Incus themselves (only the names of their bridges), a computer with ufw or firewalld really running, a screen reader. Gufw itself couldn't be run beside it.

The interface is in English, Portuguese and Spanish; the languages are in `i18n/`. To run the tests: `cmake --build build --target tst_rules tst_filter tst_engine tst_service tst_window && ctest --test-dir build`. They load rules only in network namespaces that they make themselves, and never in yours. Three of them need modules of the kernel that your computer may not have loaded, and are skipped then.

## License

[GPL-3.0-or-later](LICENSE); the engine and its rules, which use libnftables, are [GPL-2.0-or-later](LICENSES/GPL-2.0-or-later.txt). See [AUTHORS](AUTHORS).
