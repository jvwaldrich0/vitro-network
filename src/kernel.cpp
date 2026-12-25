// SPDX-License-Identifier: GPL-3.0-or-later
#include "kernel.h"

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <linux/if.h>
#include <linux/if_arp.h>
#include <linux/if_link.h>
#include <linux/inet_diag.h>
#include <linux/neighbour.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <linux/sock_diag.h>
#include <linux/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{
// from net/tcp_states.h, that only the kernel has; netinet/tcp.h doesn't go together with linux/tcp.h
enum { TCP_SYN_RECV = 3, TCP_TIME_WAIT = 6, TCP_CLOSE = 7, TCP_LISTEN = 10 };

// One question whose answer is a list. Calls back for each message; false when the list isn't whole.
template<typename Each>
bool dump(int protocol, quint16 type, const void *body, size_t size, const Each &each)
{
    const int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, protocol);
    if (fd < 0)
        return false;
    const timeval wait{2, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    const int room = 1 << 20;
    setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &room, sizeof room);
    alignas(NLMSG_ALIGNTO) char out[256]{};
    auto *head = reinterpret_cast<nlmsghdr *>(out);
    head->nlmsg_len = NLMSG_LENGTH(size);
    head->nlmsg_type = type;
    head->nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
    head->nlmsg_seq = 1;
    memcpy(NLMSG_DATA(head), body, size);
    bool good = send(fd, out, head->nlmsg_len, 0) == ssize_t(head->nlmsg_len), more = good;
    alignas(NLMSG_ALIGNTO) static thread_local char in[1 << 16];
    while (more) {
        sockaddr_nl from{};
        socklen_t length = sizeof from;
        const ssize_t got = recvfrom(fd, in, sizeof in, MSG_TRUNC, reinterpret_cast<sockaddr *>(&from), &length);
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0 || got > ssize_t(sizeof in)) {
            good = false;
            break;
        }
        if (from.nl_pid != 0) // only the kernel
            continue;
        int left = int(got);
        for (auto *m = reinterpret_cast<nlmsghdr *>(in); NLMSG_OK(m, left); m = NLMSG_NEXT(m, left)) {
            if (m->nlmsg_flags & NLM_F_DUMP_INTR)
                good = false;
            if (m->nlmsg_type == NLMSG_DONE || m->nlmsg_type == NLMSG_ERROR) {
                good = good && m->nlmsg_type == NLMSG_DONE;
                more = false;
                break;
            }
            each(m);
        }
    }
    close(fd);
    return good;
}

template<typename Each>
void attributes(const void *first, int left, const Each &each)
{
    for (auto *a = static_cast<const rtattr *>(first); RTA_OK(a, left); a = RTA_NEXT(a, left))
        each(a->rta_type & NLA_TYPE_MASK, RTA_DATA(a), int(RTA_PAYLOAD(a)));
}

template<typename T>
T number(const void *from)
{
    T out;
    memcpy(&out, from, sizeof out);
    return out;
}

bool socketOf(const nlmsghdr *m, Kernel::Socket &out)
{
    if (m->nlmsg_len < NLMSG_LENGTH(sizeof(inet_diag_msg)))
        return false;
    const auto *d = static_cast<const inet_diag_msg *>(NLMSG_DATA(m));
    const bool six = d->idiag_family == AF_INET6;
    if (!six && d->idiag_family != AF_INET)
        return false;
    out.own = Ip::read(d->id.idiag_src, six);
    out.peer = Ip::read(d->id.idiag_dst, six);
    out.ownPort = ntohs(d->id.idiag_sport);
    out.peerPort = ntohs(d->id.idiag_dport);
    out.link = int(d->id.idiag_if);
    out.user = d->idiag_uid;
    out.inode = d->idiag_inode;
    out.cookie = quint64(d->id.idiag_cookie[1]) << 32 | d->id.idiag_cookie[0];
    attributes(d + 1, int(m->nlmsg_len - NLMSG_LENGTH(sizeof *d)), [&](int type, const void *data, int size) {
        if (type == INET_DIAG_PROTOCOL && size >= 1)
            out.kind = number<quint8>(data) == IPPROTO_UDP ? Kernel::Socket::Udp : Kernel::Socket::Tcp;
        else if (type == INET_DIAG_SKV6ONLY && size >= 1)
            out.only6 = number<quint8>(data);
        else if (type == INET_DIAG_INFO && size >= int(offsetof(tcp_info, tcpi_segs_out))) {
            tcp_info info{};
            memcpy(&info, data, qMin(size_t(size), sizeof info));
            out.received = qint64(info.tcpi_bytes_received);
            out.sent = qint64(info.tcpi_bytes_acked ? info.tcpi_bytes_acked - 1 : 0); // the greeting counts as one
            out.delay = info.tcpi_rtt ? int(info.tcpi_rtt) : -1;
        }
    });
    return true;
}
}

QList<Kernel::Link> Kernel::links()
{
    QList<Link> out;
    ifinfomsg ask{};
    dump(NETLINK_ROUTE, RTM_GETLINK, &ask, sizeof ask, [&](const nlmsghdr *m) {
        if (m->nlmsg_type != RTM_NEWLINK || m->nlmsg_len < NLMSG_LENGTH(sizeof(ifinfomsg)))
            return;
        const auto *d = static_cast<const ifinfomsg *>(NLMSG_DATA(m));
        Link link{.index = d->ifi_index, .ether = d->ifi_type == ARPHRD_ETHER && !(d->ifi_flags & (IFF_NOARP | IFF_POINTOPOINT)), .up = bool(d->ifi_flags & IFF_UP) && bool(d->ifi_flags & IFF_RUNNING), .loop = bool(d->ifi_flags & IFF_LOOPBACK)};
        attributes(IFLA_RTA(d), int(m->nlmsg_len - NLMSG_LENGTH(sizeof *d)), [&](int type, const void *data, int size) {
            if (type == IFLA_IFNAME)
                link.name = QString::fromUtf8(static_cast<const char *>(data), qstrnlen(static_cast<const char *>(data), size));
            else if (type == IFLA_ADDRESS && size == 6)
                link.mac = QByteArray(static_cast<const char *>(data), 6);
            else if (type == IFLA_STATS64 && size >= int(offsetof(rtnl_link_stats64, rx_errors))) {
                rtnl_link_stats64 stats{};
                memcpy(&stats, data, offsetof(rtnl_link_stats64, rx_errors));
                link.received = stats.rx_bytes;
                link.sent = stats.tx_bytes;
            } else if (type == IFLA_LINKINFO)
                attributes(data, size, [&](int type, const void *data, int size) {
                    if (type == IFLA_INFO_KIND)
                        link.kind = QByteArray(static_cast<const char *>(data), qstrnlen(static_cast<const char *>(data), size));
                });
        });
        out << link;
    });
    return out;
}

QList<Kernel::Address> Kernel::addresses()
{
    QList<Address> out;
    ifaddrmsg ask{};
    dump(NETLINK_ROUTE, RTM_GETADDR, &ask, sizeof ask, [&](const nlmsghdr *m) {
        if (m->nlmsg_type != RTM_NEWADDR || m->nlmsg_len < NLMSG_LENGTH(sizeof(ifaddrmsg)))
            return;
        const auto *d = static_cast<const ifaddrmsg *>(NLMSG_DATA(m));
        if (d->ifa_family != AF_INET && d->ifa_family != AF_INET6)
            return;
        const bool six = d->ifa_family == AF_INET6;
        Address address{.link = int(d->ifa_index), .ip = {}, .prefix = d->ifa_prefixlen};
        bool local = false;
        attributes(IFA_RTA(d), int(m->nlmsg_len - NLMSG_LENGTH(sizeof *d)), [&](int type, const void *data, int size) {
            // in a tunnel IFA_ADDRESS is the other side
            if (size == (six ? 16 : 4) && (type == IFA_LOCAL || (type == IFA_ADDRESS && !local))) {
                address.ip = Ip::read(data, six);
                local = local || type == IFA_LOCAL;
            }
        });
        out << address;
    });
    return out;
}

QList<Kernel::Gateway> Kernel::gateways()
{
    QList<Gateway> out;
    rtmsg ask{};
    ask.rtm_family = AF_INET;
    dump(NETLINK_ROUTE, RTM_GETROUTE, &ask, sizeof ask, [&](const nlmsghdr *m) {
        if (m->nlmsg_type != RTM_NEWROUTE || m->nlmsg_len < NLMSG_LENGTH(sizeof(rtmsg)))
            return;
        const auto *d = static_cast<const rtmsg *>(NLMSG_DATA(m));
        if (d->rtm_family != AF_INET || d->rtm_dst_len != 0 || d->rtm_type != RTN_UNICAST)
            return;
        Gateway one;
        quint32 table = d->rtm_table;
        attributes(RTM_RTA(d), int(m->nlmsg_len - NLMSG_LENGTH(sizeof *d)), [&](int type, const void *data, int size) {
            if (size != 4)
                return;
            if (type == RTA_GATEWAY)
                one.ip = Ip::read(data, false);
            else if (type == RTA_OIF)
                one.link = number<int>(data);
            else if (type == RTA_PRIORITY)
                one.metric = number<quint32>(data);
            else if (type == RTA_TABLE)
                table = number<quint32>(data);
        });
        if (table == RT_TABLE_MAIN && one.link)
            out << one;
    });
    std::ranges::stable_sort(out, {}, &Gateway::metric);
    return out;
}

static bool neighbourOf(const nlmsghdr *m, Kernel::Neighbour &out)
{
    if (m->nlmsg_type != RTM_NEWNEIGH || m->nlmsg_len < NLMSG_LENGTH(sizeof(ndmsg)))
        return false;
    const auto *d = static_cast<const ndmsg *>(NLMSG_DATA(m));
    if ((d->ndm_family != AF_INET && d->ndm_family != AF_INET6) || (d->ndm_flags & NTF_PROXY))
        return false;
    const bool six = d->ndm_family == AF_INET6;
    out = {};
    out.link = d->ndm_ifindex;
    out.fresh = d->ndm_state & NUD_REACHABLE;
    out.asking = d->ndm_state & (NUD_DELAY | NUD_PROBE | NUD_INCOMPLETE);
    attributes(reinterpret_cast<const char *>(d) + NLMSG_ALIGN(sizeof *d), int(m->nlmsg_len - NLMSG_LENGTH(sizeof *d)), [&](int type, const void *data, int size) {
        if (type == NDA_DST && size == (six ? 16 : 4))
            out.ip = Ip::read(data, six);
        else if (type == NDA_LLADDR && size == 6)
            out.mac = QByteArray(static_cast<const char *>(data), 6);
    });
    // what never answered, has no address of hardware, or isn't one device
    return !(d->ndm_state & (NUD_FAILED | NUD_NOARP | NUD_PERMANENT)) && out.mac.size() == 6 && !(uchar(out.mac[0]) & 1) && out.mac != QByteArray(6, '\0') && !out.ip.any() && !out.ip.group();
}

QList<Kernel::Neighbour> Kernel::neighbours(int link)
{
    QList<Neighbour> out;
    ndmsg ask{};
    dump(NETLINK_ROUTE, RTM_GETNEIGH, &ask, sizeof ask, [&](const nlmsghdr *m) {
        if (Neighbour one; neighbourOf(m, one) && (!link || one.link == link))
            out << one;
    });
    return out;
}

QList<Kernel::Neighbour> Kernel::readNeighbours(const QByteArray &messages)
{
    QList<Neighbour> out;
    int left = int(messages.size());
    for (auto *m = reinterpret_cast<const nlmsghdr *>(messages.constData()); NLMSG_OK(m, left); m = NLMSG_NEXT(m, left))
        if (Neighbour one; neighbourOf(m, one))
            out << one;
    return out;
}

bool Kernel::sockets(QList<Socket> &out)
{
    bool good = true;
    for (const int protocol : {IPPROTO_TCP, IPPROTO_UDP})
        for (const int family : {AF_INET, AF_INET6}) {
            inet_diag_req_v2 ask{};
            ask.sdiag_family = family;
            ask.sdiag_protocol = protocol;
            // without the ones that wait for nothing but time: they have no program and no numbers
            ask.idiag_states = protocol == IPPROTO_TCP ? 0xfff & ~(1u << TCP_TIME_WAIT | 1u << TCP_SYN_RECV | 1u << TCP_CLOSE | 1u << 12) : ~0u;
            ask.idiag_ext = protocol == IPPROTO_TCP ? 1 << (INET_DIAG_INFO - 1) : 0;
            good &= dump(NETLINK_SOCK_DIAG, SOCK_DIAG_BY_FAMILY, &ask, sizeof ask, [&](const nlmsghdr *m) {
                if (m->nlmsg_type != SOCK_DIAG_BY_FAMILY)
                    return;
                Socket one;
                if (!socketOf(m, one))
                    return;
                one.kind = protocol == IPPROTO_TCP ? Socket::Tcp : Socket::Udp;
                one.listening = one.kind == Socket::Tcp ? static_cast<const inet_diag_msg *>(NLMSG_DATA(m))->idiag_state == TCP_LISTEN : one.peerPort == 0;
                out << one;
            });
        }
    return good;
}

Kernel::Ending::Ending()
{
    m_fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_SOCK_DIAG);
    if (m_fd < 0)
        return;
    const int room = 4 << 20; // the kernel gives less than that without a right
    setsockopt(m_fd, SOL_SOCKET, SO_RCVBUF, &room, sizeof room);
    sockaddr_nl own{};
    own.nl_family = AF_NETLINK;
    own.nl_groups = 1u << (SKNLGRP_INET_TCP_DESTROY - 1) | 1u << (SKNLGRP_INET6_TCP_DESTROY - 1);
    if (bind(m_fd, reinterpret_cast<sockaddr *>(&own), sizeof own) != 0) {
        close(m_fd);
        m_fd = -1;
    }
}

Kernel::Ending::~Ending()
{
    if (m_fd >= 0)
        close(m_fd);
}

QList<Kernel::Socket> Kernel::Ending::take(bool *lost)
{
    QList<Socket> out;
    alignas(NLMSG_ALIGNTO) static thread_local char in[1 << 14];
    for (;;) {
        sockaddr_nl from{};
        socklen_t length = sizeof from;
        const ssize_t got = recvfrom(m_fd, in, sizeof in, 0, reinterpret_cast<sockaddr *>(&from), &length);
        if (got < 0 && errno == ENOBUFS) { // too many at once
            if (lost)
                *lost = true;
            continue;
        }
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0)
            return out;
        if (from.nl_pid != 0)
            continue;
        int left = int(got);
        for (auto *m = reinterpret_cast<nlmsghdr *>(in); NLMSG_OK(m, left); m = NLMSG_NEXT(m, left))
            if (Socket one; m->nlmsg_type == SOCK_DIAG_BY_FAMILY && socketOf(m, one) && one.received >= 0)
                out << one;
    }
}
