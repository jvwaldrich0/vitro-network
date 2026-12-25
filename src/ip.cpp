// SPDX-License-Identifier: GPL-3.0-or-later
#include "kernel.h"

#include <QHashFunctions>
#include <algorithm>
#include <arpa/inet.h>
#include <cstring>

Ip Ip::v4(quint32 number)
{
    Ip ip;
    ip.bytes = {uchar(number >> 24), uchar(number >> 16), uchar(number >> 8), uchar(number)};
    return ip;
}

Ip Ip::read(const void *bytes, bool six)
{
    static const uchar mapped[12]{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    const auto *from = static_cast<const uchar *>(bytes);
    Ip ip;
    if (six && memcmp(from, mapped, 12) == 0) {
        six = false;
        from += 12;
    }
    ip.six = six;
    memcpy(ip.bytes.data(), from, six ? 16 : 4);
    return ip;
}

Ip Ip::parse(const QString &text)
{
    uchar bytes[16];
    const QByteArray latin = text.toLatin1();
    if (inet_pton(AF_INET, latin.constData(), bytes) == 1)
        return read(bytes, false);
    if (inet_pton(AF_INET6, latin.constData(), bytes) == 1)
        return read(bytes, true);
    return {};
}

bool Ip::any() const { return std::ranges::all_of(bytes, [](uchar b) { return !b; }); }
bool Ip::loopback() const { return six ? !any() && bytes[15] == 1 && std::all_of(bytes.begin(), bytes.begin() + 15, [](uchar b) { return !b; }) : bytes[0] == 127; }
bool Ip::group() const { return six ? bytes[0] == 0xff : bytes[0] >= 224; }
bool Ip::linkLocal() const { return six ? bytes[0] == 0xfe && (bytes[1] & 0xc0) == 0x80 : bytes[0] == 169 && bytes[1] == 254; }

bool Ip::within(const Ip &other, int prefix) const
{
    if (six != other.six || prefix < 0 || prefix > (six ? 128 : 32))
        return false;
    const int whole = prefix / 8, rest = prefix % 8;
    if (memcmp(bytes.data(), other.bytes.data(), whole) != 0)
        return false;
    return !rest || !((bytes[whole] ^ other.bytes[whole]) >> (8 - rest));
}

QString Ip::text() const
{
    char out[INET6_ADDRSTRLEN] = "";
    inet_ntop(six ? AF_INET6 : AF_INET, bytes.data(), out, sizeof out);
    return QString::fromLatin1(out);
}

size_t qHash(const Ip &ip, size_t seed) { return qHashBits(ip.bytes.data(), 16, seed); }
