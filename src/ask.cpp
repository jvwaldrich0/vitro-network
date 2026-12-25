// SPDX-License-Identifier: GPL-3.0-or-later
#include "ask.h"

#include <QtEndian>

using namespace Qt::StringLiterals;

QByteArrayList Ask::backwards(const Ip &ip)
{
    QByteArrayList out;
    if (ip.six) {
        for (int i = 15; i >= 0; --i)
            out << QByteArray::number(ip.bytes[i] & 15, 16) << QByteArray::number(ip.bytes[i] >> 4, 16);
        return out << "ip6"_ba << "arpa"_ba;
    }
    for (int i = 3; i >= 0; --i)
        out << QByteArray::number(ip.bytes[i]);
    return out << "in-addr"_ba << "arpa"_ba;
}

static void put(QByteArray &out, quint16 value)
{
    out += char(value >> 8);
    out += char(value);
}

QByteArray Ask::dns(quint16 id, const QByteArrayList &name, quint16 type, bool recurse)
{
    QByteArray out;
    put(out, id);
    put(out, recurse ? 0x0100 : 0);
    for (const quint16 count : {1, 0, 0, 0})
        put(out, count);
    for (const QByteArray &label : name) {
        out += char(label.size());
        out += label;
    }
    out += '\0';
    put(out, type);
    put(out, 1);
    return out;
}

namespace
{
struct Reader {
    const QByteArray &packet;
    qsizetype at = 0;
    bool good = true;

    bool has(qsizetype more)
    {
        good = good && more >= 0 && at + more <= packet.size();
        return good;
    }
    quint16 two()
    {
        if (!has(2))
            return 0;
        at += 2;
        return qFromBigEndian<quint16>(packet.constData() + at - 2);
    }
    void skip(qsizetype more)
    {
        if (has(more))
            at += more;
    }
    // A name can point to an earlier place, but only backwards, so that it always ends
    QByteArrayList name()
    {
        QByteArrayList out;
        qsizetype place = at, end = -1, limit = at, whole = 0;
        while (good) {
            if (place >= packet.size()) {
                good = false;
                break;
            }
            const uchar size = uchar(packet[place]);
            if (size >= 0xc0) {
                if (place + 1 >= packet.size()) {
                    good = false;
                    break;
                }
                const qsizetype to = (size & 0x3f) << 8 | uchar(packet[place + 1]);
                if (end < 0)
                    end = place + 2;
                good = to < limit;
                place = limit = to;
                continue;
            }
            if (size > 63) {
                good = false;
                break;
            }
            ++place;
            if (!size)
                break;
            whole += size + 1;
            if (whole > 254 || place + size > packet.size()) {
                good = false;
                break;
            }
            out << packet.sliced(place, size);
            place += size;
        }
        at = end < 0 ? place : end;
        return good ? out : QByteArrayList();
    }
};

bool same(const QByteArrayList &a, const QByteArrayList &b)
{
    if (a.size() != b.size())
        return false;
    for (qsizetype i = 0; i < a.size(); ++i)
        if (a[i].compare(b[i], Qt::CaseInsensitive) != 0)
            return false;
    return true;
}
}

std::optional<Ask::Answer> Ask::answer(const QByteArray &packet, quint16 id, const QByteArrayList &name, quint16 type)
{
    Reader in{packet};
    if (in.two() != id)
        return {};
    const quint16 flags = in.two(), questions = in.two(), answers = in.two();
    in.skip(4);
    if (!in.good || !(flags & 0x8000) || questions > 1)
        return {};
    if (questions) { // mDNS may leave it out
        const auto asked = in.name();
        const quint16 kind = in.two();
        in.skip(2);
        if (!in.good || kind != type || !same(asked, name))
            return {};
    }
    Answer out{flags & 15, {}};
    for (int i = 0; i < answers && i < 50; ++i) {
        const auto of = in.name();
        const quint16 kind = in.two();
        in.skip(6);
        const quint16 size = in.two();
        if (!in.has(size))
            break;
        const qsizetype next = in.at + size;
        if (kind == 12 && type == 12 && (same(of, name) || questions)) { // with a question also behind a CNAME
            const auto found = in.name();
            if (in.good && in.at == next && !found.isEmpty()) {
                out.name = found;
                break;
            }
        }
        in.good = true;
        in.at = next;
    }
    if (!questions && out.name.isEmpty())
        return {};
    return out;
}

QByteArray Ask::windows(quint16 id)
{
    QByteArray out;
    put(out, id);
    for (const quint16 value : {0, 1, 0, 0, 0})
        put(out, value);
    out += "\x20" "CKAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"_ba; // "*"
    out += '\0';
    put(out, 0x21); // the state of the node
    put(out, 1);
    return out;
}

std::optional<QByteArray> Ask::windowsName(const QByteArray &packet, quint16 id)
{
    Reader in{packet};
    if (in.two() != id || !(in.two() & 0x8000))
        return {};
    const quint16 questions = in.two(), answers = in.two();
    in.skip(4);
    if (questions || !answers)
        return {};
    in.name();
    const quint16 kind = in.two();
    in.skip(6);
    in.skip(2);
    if (!in.has(1) || kind != 0x21)
        return {};
    const int count = uchar(packet[in.at++]);
    for (int i = 0; i < count && in.has(18); ++i, in.at += 18) {
        const bool group = uchar(packet[in.at + 16]) & 0x80;
        if (packet[in.at + 15] == 0 && !group)
            if (const QByteArray name = packet.sliced(in.at, 15).trimmed(); !name.isEmpty())
                return name;
    }
    return {};
}
