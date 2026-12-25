// SPDX-License-Identifier: GPL-3.0-or-later
#include "text.h"

using namespace Qt::StringLiterals;

QString Text::name(const QByteArray &bytes, qsizetype most)
{
    const QString text = QString::fromUtf8(bytes.first(qMin(bytes.size(), most * 4))); // what isn't UTF-8 becomes U+FFFD
    QString out;
    out.reserve(text.size());
    for (const QChar one : text) {
        const char16_t c = one.unicode();
        if (c < 0x20)
            out += QChar(0x2400 + c); // ␊
        else if (c == 0x7f)
            out += QChar(0x2421);
        else if ((c >= 0x80 && c < 0xa0) || c == 0xad || c == 0x61c || c == 0x180e || c == 0x200b || c == 0x200e || c == 0x200f || (c >= 0x2028 && c <= 0x202e) || (c >= 0x2060 && c <= 0x206f) || c == 0xfeff || (c >= 0xfff0 && c < 0xfffc))
            out += u"<U+%1>"_s.arg(uint(c), 4, 16, QChar(u'0')).toUpper();
        else
            out += one;
    }
    if (out.size() > most)
        out = out.first(out[most - 1].isHighSurrogate() ? most - 1 : most) + u'…';
    return out;
}
