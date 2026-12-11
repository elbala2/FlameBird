/*
 * Copyright (c) 2026-present, the FlameBird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/Array.h>
#include <AK/QuickSort.h>
#include <LibCore/Resource.h>
#include <UI/Qt/FlameBird/SpaceIcons.h>
#include <UI/Qt/FlameBird/SpaceStore.h>
#include <UI/Qt/StringUtils.h>

#include <QBuffer>
#include <QFile>
#include <QFont>
#include <QFontMetricsF>
#include <QHash>
#include <QImageReader>
#include <QPainter>
#include <QRegularExpression>

namespace Ladybird {

static constexpr auto TABLER_ICONS_URI = "resource://ladybird/tabler-icons.tsv"sv;

// Icons that suit a space, shown before anything is searched.
static constexpr Array suggested_icon_names {
    "home", "briefcase", "building", "school", "book", "notebook", "code", "terminal-2",
    "device-laptop", "rocket", "bulb", "palette", "brush", "camera", "photo", "movie",
    "music", "headphones", "device-gamepad-2", "ball-football", "barbell", "run", "bike", "plane",
    "world", "map-pin", "shopping-cart", "basket", "wallet", "coin", "chart-bar", "chart-pie",
    "news", "message-circle", "mail", "calendar", "clock", "checklist", "flask", "microscope",
    "heart", "star", "flame", "bolt", "moon", "sun", "leaf", "plant",
    "mountain", "beach", "coffee", "pizza", "chef-hat", "paw", "baby-carriage", "users",
    "lock", "shield", "tool", "settings", "cloud", "database", "server", "brand-github",
};

TablerIcons& TablerIcons::the()
{
    static TablerIcons icons;
    return icons;
}

TablerIcons::TablerIcons()
{
    auto resource = Core::Resource::load_from_uri(TABLER_ICONS_URI);
    if (resource.is_error())
        return;
    QFile file(qstring_from_ak_string(resource.value()->filesystem_path()));
    if (!file.open(QIODevice::ReadOnly))
        return;
    while (!file.atEnd()) {
        auto line = file.readLine();
        if (line.startsWith('#'))
            continue;
        line = line.trimmed();
        auto first_tab = line.indexOf('\t');
        auto second_tab = first_tab < 0 ? -1 : line.indexOf('\t', first_tab + 1);
        if (second_tab < 0)
            continue;
        m_entries.append(Entry {
            QString::fromUtf8(line.left(first_tab)),
            QString::fromUtf8(line.mid(first_tab + 1, second_tab - first_tab - 1)),
            line.mid(second_tab + 1),
        });
    }
}

Optional<size_t> TablerIcons::find(QString const& name) const
{
    // NB: The entries are sorted by name.
    size_t low = 0;
    size_t high = m_entries.size();
    while (low < high) {
        auto middle = (low + high) / 2;
        auto comparison = QString::compare(m_entries[middle].name, name);
        if (comparison == 0)
            return middle;
        if (comparison < 0)
            low = middle + 1;
        else
            high = middle;
    }
    return {};
}

Vector<size_t> TablerIcons::search(QString const& query, size_t limit) const
{
    auto words = query.toLower().split(QRegularExpression(QStringLiteral("[\\s,]+")), Qt::SkipEmptyParts);
    if (words.isEmpty())
        return suggestions();

    struct Match {
        size_t index;
        int score;
    };
    Vector<Match> matches;
    for (size_t index = 0; index < m_entries.size(); ++index) {
        auto const& entry = m_entries[index];
        int score = 0;
        bool all_match = true;
        for (auto const& word : words) {
            if (entry.name == word)
                score += 100;
            else if (entry.name.startsWith(word))
                score += 60;
            else if (entry.name.contains(word))
                score += 40;
            else if (entry.words.contains(word))
                score += 10;
            else {
                all_match = false;
                break;
            }
        }
        if (!all_match)
            continue;
        // Shorter names are the plainer icons, which come before their variants.
        score -= entry.name.size() / 4;
        matches.append({ index, score });
    }
    quick_sort(matches, [&](auto const& a, auto const& b) {
        if (a.score != b.score)
            return a.score > b.score;
        return m_entries[a.index].name < m_entries[b.index].name;
    });

    Vector<size_t> result;
    for (size_t i = 0; i < matches.size() && i < limit; ++i)
        result.append(matches[i].index);
    return result;
}

Vector<size_t> TablerIcons::suggestions() const
{
    Vector<size_t> result;
    for (auto const* name : suggested_icon_names) {
        if (auto index = find(QString::fromLatin1(name)); index.has_value())
            result.append(*index);
    }
    return result;
}

QPixmap TablerIcons::pixmap(size_t index, QColor const& color, int side, qreal device_pixel_ratio, qreal stroke_width) const
{
    static QHash<QString, QPixmap> cache;
    auto const& entry = m_entries[index];
    auto key = QStringLiteral("%1|%2|%3|%4|%5").arg(entry.name, color.name(QColor::HexArgb)).arg(side).arg(device_pixel_ratio).arg(stroke_width);
    if (auto it = cache.constFind(key); it != cache.constEnd())
        return *it;

    QByteArray svg;
    svg += "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"";
    svg += color.name(QColor::HexRgb).toLatin1();
    svg += "\" stroke-opacity=\"";
    svg += QByteArray::number(color.alphaF(), 'f', 3);
    svg += "\" stroke-width=\"";
    svg += QByteArray::number(stroke_width, 'f', 2);
    svg += "\" stroke-linecap=\"round\" stroke-linejoin=\"round\">";
    svg += entry.body;
    svg += "</svg>";

    QBuffer buffer(&svg);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "svg");
    auto pixel_side = qRound(side * device_pixel_ratio);
    reader.setScaledSize({ pixel_side, pixel_side });
    auto image = reader.read();
    QPixmap pixmap;
    if (!image.isNull()) {
        pixmap = QPixmap::fromImage(image);
        pixmap.setDevicePixelRatio(device_pixel_ratio);
    }
    if (cache.size() > 2000)
        cache.clear();
    cache.insert(key, pixmap);
    return pixmap;
}

bool is_tabler_icon(QString const& icon)
{
    return icon.startsWith(QLatin1String(TABLER_ICON_PREFIX));
}

QString tabler_icon_name(QString const& icon)
{
    return icon.mid(static_cast<int>(strlen(TABLER_ICON_PREFIX)));
}

QPixmap space_icon_pixmap(QString const& icon, QString const& name, QColor const& color, int side, qreal device_pixel_ratio)
{
    if (is_tabler_icon(icon)) {
        auto& icons = TablerIcons::the();
        if (auto index = icons.find(tabler_icon_name(icon)); index.has_value()) {
            auto pixmap = icons.pixmap(*index, color, side, device_pixel_ratio, side <= 18 ? 1.75 : 2);
            if (!pixmap.isNull())
                return pixmap;
        }
    }

    auto text = icon.trimmed();
    if (text.isEmpty() || is_tabler_icon(text))
        text = name.trimmed().left(1).toUpper();
    if (text.isEmpty())
        text = QStringLiteral("?");

    QPixmap pixmap(QSize(side, side) * device_pixel_ratio);
    pixmap.setDevicePixelRatio(device_pixel_ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);
    QFont font;
    font.setWeight(QFont::DemiBold);
    // An emoji fills the square; letters are a little smaller, and two of them smaller still.
    auto is_letters = text.at(0).isLetterOrNumber();
    auto fraction = is_letters ? (text.size() > 1 ? 0.56 : 0.72) : 0.82;
    font.setPixelSize(max(6, qRound(side * fraction)));
    painter.setFont(font);
    painter.setPen(color);
    painter.drawText(QRectF(0, 0, side, side), Qt::AlignCenter, text);
    return pixmap;
}

QPixmap space_icon_pixmap(Space const& space, QColor const& color, int side, qreal device_pixel_ratio)
{
    return space_icon_pixmap(qstring_from_ak_string(space.icon), qstring_from_ak_string(space.name), color, side, device_pixel_ratio);
}

QIcon space_icon(Space const& space, QColor const& color, int side, qreal device_pixel_ratio)
{
    return QIcon(space_icon_pixmap(space, color, side, device_pixel_ratio));
}

}
