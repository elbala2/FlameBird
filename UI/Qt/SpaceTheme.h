/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/String.h>
#include <AK/Vector.h>

#include <QColor>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRectF>
#include <QString>

namespace Ladybird::SpaceTheme {

// FlameBird: the spaces' colors are kept as "#RRGGBBAA", as on the web. (Qt reads eight digits as "#AARRGGBB".)
inline QColor color_from_hex(QString const& hex)
{
    if (hex.size() == 9 && hex.startsWith('#')) {
        bool ok = false;
        auto value = hex.mid(1).toUInt(&ok, 16);
        if (ok)
            return QColor((value >> 24) & 0xff, (value >> 16) & 0xff, (value >> 8) & 0xff, value & 0xff);
    }
    return QColor(hex);
}

inline QString hex_from_color(QColor const& color)
{
    return QStringLiteral("#%1%2%3%4")
        .arg(color.red(), 2, 16, QLatin1Char('0'))
        .arg(color.green(), 2, 16, QLatin1Char('0'))
        .arg(color.blue(), 2, 16, QLatin1Char('0'))
        .arg(color.alpha(), 2, 16, QLatin1Char('0'))
        .toUpper();
}

// The colors blend across the area from its top corner to the opposite bottom one.
inline void paint_tint(QPainter& painter, QRectF const& rect, Vector<QColor> const& colors, QPainterPath const* clip = nullptr)
{
    if (colors.is_empty())
        return;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    if (colors.size() == 1) {
        painter.setBrush(colors.first());
    } else {
        QLinearGradient gradient(rect.topLeft(), rect.bottomRight());
        for (size_t index = 0; index < colors.size(); ++index)
            gradient.setColorAt(static_cast<qreal>(index) / static_cast<qreal>(colors.size() - 1), colors[index]);
        painter.setBrush(gradient);
    }
    if (clip)
        painter.drawPath(*clip);
    else
        painter.drawRect(rect);
    painter.restore();
}

}
