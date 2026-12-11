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


// The color the sidebar shows at a point: its own, with the space's gradient over it there. The point is given as how
// far along the gradient it lies, from 0 at its top corner to 1 at the opposite bottom one.
inline QColor tinted_color_at(QColor const& base, Vector<QColor> const& colors, qreal position)
{
    if (colors.is_empty())
        return base;
    QColor tint = colors.first();
    if (colors.size() > 1) {
        position = qBound(0.0, position, 1.0) * static_cast<qreal>(colors.size() - 1);
        auto index = min(static_cast<size_t>(position), colors.size() - 2);
        auto fraction = position - static_cast<qreal>(index);
        auto const& from = colors[index];
        auto const& to = colors[index + 1];
        tint = QColor::fromRgbF(
            static_cast<float>(from.redF() + ((to.redF() - from.redF()) * fraction)),
            static_cast<float>(from.greenF() + ((to.greenF() - from.greenF()) * fraction)),
            static_cast<float>(from.blueF() + ((to.blueF() - from.blueF()) * fraction)),
            static_cast<float>(from.alphaF() + ((to.alphaF() - from.alphaF()) * fraction)));
    }
    auto alpha = tint.alphaF();
    return QColor::fromRgbF(
        static_cast<float>((base.redF() * (1 - alpha)) + (tint.redF() * alpha)),
        static_cast<float>((base.greenF() * (1 - alpha)) + (tint.greenF() * alpha)),
        static_cast<float>((base.blueF() * (1 - alpha)) + (tint.blueF() * alpha)));
}

// A dividing line that stands out from the color it lies on: dark over a light color, light over a dark one.
inline QColor contrasting_line_color(QColor const& background)
{
    auto luminance = (0.2126 * background.redF()) + (0.7152 * background.greenF()) + (0.0722 * background.blueF());
    return luminance > 0.5 ? QColor(0, 0, 0, 74) : QColor(255, 255, 255, 84);
}

}
