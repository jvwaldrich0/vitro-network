<div align="center">

<img src="data/icon.svg" alt="" width="96">

# Vitro Network

**See which programs use your network, which doors are open, and who else is there. For KDE Plasma 6, in dark and light glass.**

![KDE Plasma 6](https://img.shields.io/badge/KDE_Plasma-6-1D99F3?logo=kde&logoColor=white)
![Qt 6](https://img.shields.io/badge/Qt-6-41CD52?logo=qt&logoColor=white)
[![GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-green)](LICENSE)

<img src="docs/dark.webp" alt="The traffic of each program, with the seven connections of Firefox beside it, in dark glass" width="860">
<img src="docs/light.webp" alt="The devices of a home network, with the open ports of a network disk, in light glass" width="860">

</div>

Made to sit next to [Vitro](https://github.com/jvwaldrich0/vitro). It works with any Plasma theme, and follows your colors and accent. The computer, the devices and the addresses in the pictures are invented.

- **[Traffic](#traffic)**: the speed and the total of each program, live, and where each connection goes.
- **[Open ports](#open-ports)**: what waits for others on this computer, and whether only this computer can reach it or the whole network.
- **[Devices](#devices)**: who is on your network, with name, maker and the day when you first saw them. Only when you ask.
- **[Connection](#connection)**: is it the router, the internet or the names? A test of eight seconds tells.
- **No root, no password, no packets read.** It runs with your own rights and asks the kernel what it already counts.
- **Quiet**: opening the window sends nothing into the network. What does send something has a button, and says what it sends.

## Traffic

The numbers come from the counters that the kernel keeps for each TCP connection, so they are bytes, not estimates. Connections that open and close between two looks are counted as well.

| What can't be seen without root | What the window does |
|---|---|
| The bytes of UDP, which browsers use for a part of the web | Marks the program with *UDP* and the connection with *not measured* |
| Which program of another user, or of the system, has a connection | Puts it under the name of that user, such as *System (root)* |
| Which program had a connection that was already over when it was first seen | Puts it under *Already ended* |

The speed at the top is that of the network card and has everything, so it can be higher than the sum of the programs.

An address is shown as an address. To turn it into a name, somebody has to be asked, so that happens for one address, when you choose it from the menu, and the window says who will see the question.

## Open ports

Sorted by who can reach them: the network, only containers and virtual machines, or only this computer. A firewall may still stop others, and only root can read its rules, so the window doesn't pretend to know.

## Devices

The first time in each network there is a question: is it yours? In a hotel, at work or in a café, looking for devices may not be allowed. A Wi-Fi without a password gets a clearer warning, and *Not mine, but I may* keeps nothing.

- It looks only in the network that this computer is in, at no more than 512 addresses, and slowly. There is no field to type an address or a range.
- Never through a VPN, and into the network of Docker or of virtual machines only when you choose that one. Every packet is made so that it can't pass a router.
- Devices that hide from a ping are found too, because the kernel had to learn their hardware address.
- Names come from the device itself (mDNS, NetBIOS) or from the router. The makers come from the list that systemd has on your disk.
- You can give a device a name of your own. It stays on this computer, as does the whole list.

**Open ports of a device**: 68 usual ones, for a device that was just found in your own network, after a question. It connects and hangs up, eight at a time. It doesn't try passwords, versions or weaknesses, and doesn't hide itself.

**New devices**: turned on for one network, a small service tells you when somebody appears that wasn't there before. It sends nothing: it hears what the kernel notes about its neighbours, so it notices only those that talk to this computer or call out to everybody. Phones that change their address each time are announced once a day at most. It is off until you turn it on.

## Connection

Twenty pings to the router and twenty to `1.1.1.1`, and five questions to your DNS server. You see the delay, how much it varies, what got lost, and in one sentence where the trouble is.

## What it leaves to others

- **Reading packets**: [Wireshark](https://www.wireshark.org) does it far better, and it needs rights that this app doesn't want to have.
- **Blocking programs or ports** is the job of a firewall.
- **Wi-Fi, VPN and addresses** stay in the settings of Plasma.
- **Processor, memory and disks** are in [Vitro Monitor](https://github.com/jvwaldrich0/vitro-monitor).
- Countries and owners of addresses, warnings when a program uses much, lists as a file, and scans of other networks. [Sniffnet](https://sniffnet.net) and [Angry IP Scanner](https://angryip.org) have them.
- A history of days or months. The totals count from when the window opened, and each connection has its own since it began.

## How fast, how light

| | |
|---|---|
| The window appears | 0.11 to 0.14 s |
| Memory | 47 MB, half of it shared with other Qt programs, and 57 MB with 10,000 connections |
| Processor, window open | 1 % of one core, and 2 % with 10,000 connections |
| Processor, minimized | none |
| The service, when you turn it on | 11 MB, and it sleeps until the kernel has news |
| Looking through 254 addresses | 12 s |

## Install

You need Qt 6.9 or later, KWindowSystem 6, KConfig 6, systemd, CMake and a C++20 compiler. On Arch Linux:

```sh
sudo pacman -S --needed base-devel git cmake qt6-declarative qt6-svg qt6-tools kwindowsystem kconfig
git clone https://github.com/jvwaldrich0/vitro-network
cd vitro-network
./install.sh
```

It installs for your user only, in `~/.local`. `./install.sh --remove` takes it out and leaves the list of your devices.

```sh
vitro-network                    # the window
vitro-network --page devices     # or traffic, ports, quality
systemctl --user status vitro-network.service
```

[Dynamic Island](https://github.com/jvwaldrich0/dynamic-island) shows the speed on the pill and can open this window. It isn't needed.

## Keyboard

| Keys | |
|---|---|
| `Ctrl+1` to `Ctrl+4` | Traffic, open ports, devices, connection |
| `F5` | Look for devices, or measure the connection |
| `Ctrl+F` | Search |
| Arrows, `Enter` | Go through a list, open a line |
| `Menu` | What can be done with a device |
| `F2` | Give a device a name |
| `Escape` | Close, back |

## Status

Early, and developed on one machine: Arch Linux, Plasma 6.7, Qt 6.12. All of the tests ran in invented networks inside of the kernel. **No real Wi-Fi, router or phone was asked anything yet.**

- The counters were compared with `ss` for 80 connections, the same to the byte, and with files of a known size.
- The devices were compared with `nmap` in an invented home with real `dnsmasq` and `avahi`: all that it found, and one more that hides from pings. The open ports of three of them were the same.
- 30 ms of delay and 20 % of loss, made on purpose, were measured as 30.1 ms and 16 to 18 of 20.
- In a virtual machine with the real systemd: the service, the notices, a cable pulled out, and what it is allowed to do.
- Names and answers come from strangers. They are shown as plain text, with odd characters made visible, and what reads them went through 84 million broken packets with the sanitizers of the compiler.
- The important protections were also taken out one at a time, to see that the tests notice. They notice all 43.
- Not tried: a screen reader, IPv6 without IPv4, networks with hundreds of devices.

The interface is in English, Portuguese and Spanish; the languages are in `i18n/`. To run the tests: `cmake --build build --target tst_asking tst_traffic tst_devices tst_watch tst_window && ctest --test-dir build`. Each one makes a network of its own that has no way out, and skips what that needs when the kernel doesn't allow it.

## License

[GPL-3.0-or-later](LICENSE). See [AUTHORS](AUTHORS).
