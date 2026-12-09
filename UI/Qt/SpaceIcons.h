/*
 * Copyright (c) 2026-present, the FlameBird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/String.h>
#include <AK/Vector.h>

#include <QByteArray>
#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QString>

namespace Ladybird {

struct Space;

// FlameBird: a space's icon is an icon of Tabler's (https://tabler.io/icons), kept as "tabler:<name>", or else an emoji
// or a letter or two drawn as text.
inline constexpr auto TABLER_ICON_PREFIX = "tabler:";

class TablerIcons {
public:
    static TablerIcons& the();

    struct Entry {
        QString name;
        // The icon's category and tags, lowercase, which a search looks through after its name.
        QString words;
        QByteArray body;
    };

    bool is_loaded() const { return !m_entries.is_empty(); }
    Optional<size_t> find(QString const& name) const;
    Entry const& entry(size_t index) const { return m_entries[index]; }
    // The icons that match every word of the query, best first: a match in the name before one in the tags.
    Vector<size_t> search(QString const& query, size_t limit) const;
    // A few icons that suit a space, for before anything is searched.
    Vector<size_t> suggestions() const;
    QPixmap pixmap(size_t index, QColor const& color, int side, qreal device_pixel_ratio, qreal stroke_width = 2) const;

private:
    TablerIcons();

    Vector<Entry> m_entries;
};

bool is_tabler_icon(QString const& icon);
QString tabler_icon_name(QString const& icon);

// The space's icon, in the color given: its Tabler icon, or its emoji or letters, or else its name's first letter.
QPixmap space_icon_pixmap(QString const& icon, QString const& name, QColor const& color, int side, qreal device_pixel_ratio);
QPixmap space_icon_pixmap(Space const&, QColor const& color, int side, qreal device_pixel_ratio);
QIcon space_icon(Space const&, QColor const& color, int side, qreal device_pixel_ratio);

}
