// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "kernel.h"

#include <QByteArrayList>
#include <optional>

// The questions for a name, and what comes back. The answers are of strangers: nothing in them is believed to be well made.
namespace Ask
{
QByteArrayList backwards(const Ip &ip); // 5.2.0.192.in-addr.arpa
QByteArray dns(quint16 id, const QByteArrayList &name, quint16 type, bool recurse); // type 1 is an address, 12 is a name
struct Answer {
    int code = 0; // 0 is good, 3 is that it doesn't exist
    QByteArrayList name; // the labels of the first PTR
};
std::optional<Answer> answer(const QByteArray &packet, quint16 id, const QByteArrayList &name, quint16 type); // nothing: it isn't the answer to this

QByteArray windows(quint16 id); // NetBIOS: how are you called?
std::optional<QByteArray> windowsName(const QByteArray &packet, quint16 id);
}
