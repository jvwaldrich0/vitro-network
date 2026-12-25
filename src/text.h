// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QString>

// What strangers call themselves is bytes. What people see of it is text.
namespace Text
{
QString name(const QByteArray &bytes, qsizetype most = 120); // for the eyes: nothing invisible, no new line, not too long
}
