/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// FlameBird: The essentials' grid and the tabs that the sidebar's folders show instead of the strip.

#include <AK/TemporaryChange.h>
#include <AK/Array.h>
#include <AK/Function.h>
#include <AK/QuickSort.h>
#include <AK/ScopeGuard.h>
#include <AK/StdLibExtras.h>
#include <AK/kmalloc.h>
#include <LibCore/EventLoop.h>
#include <LibWebView/HistoryStore.h>
#include <UI/Qt/AllTabsPopover.h>
#include <UI/Qt/Application.h>
#include <UI/Qt/Bookmarks.h>
#include <UI/Qt/BrowserWindow.h>
#include <UI/Qt/FlameBird/SpaceStore.h>
#include <UI/Qt/FlameBird/SpaceTheme.h>
#include <UI/Qt/ChromeLayout.h>
#include <UI/Qt/ChromeStyle.h>
#if defined(USE_DIRECTX)
#    include <UI/Qt/FloatingSurfaceLayer.h>
#endif
#include <UI/Qt/Icon.h>
#include <UI/Qt/LadybirdButton.h>
#include <UI/Qt/FlameBird/MediaCard.h>
#include <UI/Qt/FlameBird/SpaceIcons.h>
#include <UI/Qt/SessionStore.h>
#include <UI/Qt/FlameBird/SidebarButtons.h>
#if defined(AK_OS_MACOS)
#    include <UI/Qt/MacWindow.h>
#endif
#include <UI/Qt/HiddenPageSizing.h>
#include <UI/Qt/Menu.h>
#include <UI/Qt/Motion.h>
#include <UI/Qt/Popover.h>
#include <UI/Qt/StringUtils.h>
#include <UI/Qt/SystemAppearance.h>
#include <UI/Qt/TabBar.h>
#include <UI/Qt/Theme.h>
#if defined(LADYBIRD_HAS_WAYLAND_CLIENT)
#    include <UI/Qt/WaylandWindow.h>
#endif
#include <UI/Qt/WindowControlButton.h>
#include <UI/Qt/WindowControlsReveal.h>

#include <QApplication>
#include <QColorDialog>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDataStream>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEasingCurve>
#include <QEvent>
#include <QFontMetrics>
#include <QGraphicsDropShadowEffect>
#include <QGraphicsOpacityEffect>
#include <QGraphicsPixmapItem>
#include <QGraphicsScene>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QHash>
#include <QImage>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLayoutItem>
#include <QLinearGradient>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QStaticText>
#include <QStyle>
#include <QStyleOptionButton>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariant>
#include <QVariantAnimation>
#include <QWheelEvent>
#include <QWindow>
#include <QtMath>
#include <UI/Qt/HubConnection.h>
#include <UI/Qt/FlameBird/SidebarFolders.h>
#include <UI/Qt/FlameBird/SidebarMetrics.h>
#include <UI/Qt/FlameBird/SidebarPipFrame.h>
#include <UI/Qt/FlameBird/TabBarInternals.h>

namespace Ladybird {

using namespace FlameBird;
using namespace FlameBird::TabBarInternals;

// NB: The sidebar is lighter than the tab strip, so tabs on it take the same hover fill as the toolbar's buttons.
// The most saturated color an icon is mostly drawn in, for the outline of an open essential. Grey icons have
// none.
QRgb FlameBird::prominent_icon_color(QIcon const& icon)
{
    static QHash<qint64, QRgb> s_cache;
    if (auto cached = s_cache.constFind(icon.cacheKey()); cached != s_cache.constEnd())
        return *cached;

    auto image = icon.pixmap(16, 16).toImage().convertToFormat(QImage::Format_ARGB32);
    // Colors are counted by hue, weighted by how saturated and opaque they are, and the heaviest hue wins.
    Array<qreal, 12> weights {};
    Array<qreal, 12> red {}, green {}, blue {};
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            auto color = QColor::fromRgba(image.pixel(x, y));
            if (color.alpha() < 128 || color.hsvSaturationF() < 0.3 || color.valueF() < 0.25)
                continue;
            auto bucket = clamp(color.hsvHue() / 30, 0, 11);
            auto weight = color.hsvSaturationF() * color.alphaF();
            weights[bucket] += weight;
            red[bucket] += color.redF() * weight;
            green[bucket] += color.greenF() * weight;
            blue[bucket] += color.blueF() * weight;
        }
    }
    size_t best = 0;
    for (size_t bucket = 1; bucket < weights.size(); ++bucket) {
        if (weights[bucket] > weights[best])
            best = bucket;
    }
    QRgb result = 0;
    if (weights[best] > 4) {
        auto weight = weights[best];
        result = QColor::fromRgbF(red[best] / weight, green[best] / weight, blue[best] / weight).rgba();
    }
    s_cache.insert(icon.cacheKey(), result);
    return result;
}

void TabBar::set_essentials_layout(EssentialsLayout layout)
{
    layout.max_columns = clamp(layout.max_columns, 1, 6);
    layout.tile_height = clamp(layout.tile_height, VERTICAL_TAB_HEIGHT, 72);
    if (m_essentials_layout == layout)
        return;
    m_essentials_layout = layout;
    refresh_tab_layout();
}

void TabBar::set_shows_sidebar_folders(bool shows)
{
    if (m_shows_sidebar_folders == shows)
        return;
    m_shows_sidebar_folders = shows;
    sidebar_folders_changed();
    update_sidebar_folders_geometry();
}

// The open tab of a sidebar folder's bookmark is shown by its bookmark, in the folder, rather than in the
// list of tabs. It sits at the end of the strip, which leaves it out.
int TabBar::hidden_tail_count() const
{
    if (!m_tab_widget || tab_layout() == TabLayout::Horizontal)
        return 0;
    int hidden = 0;
    for (int index = count() - 1; index >= 0; --index) {
        auto* tab = m_tab_widget->tab(index);
        if (!tab || (!tab->folder_entry_id().has_value() && !tab->is_space_placeholder()))
            break;
        ++hidden;
    }
    return hidden;
}

bool TabBar::is_hidden_tab(int index) const
{
    return index >= count() - hidden_tail_count();
}

// The tabs of a split show in the expanded sidebar as a box laid out as they are, as many rows tall as the split has
// parts one over another, with room around it and inside it. The first of them in the strip takes the box's height; the
// others take none.
static int split_box_height(int rows)
{
    return (rows * VERTICAL_TAB_HEIGHT) + (2 * SPLIT_BOX_PADDING);
}

int TabBar::split_height_of(int index) const
{
    if (!m_tab_widget || tab_layout() != TabLayout::VerticalExpanded || index < 0 || index >= count() || is_hidden_tab(index))
        return VERTICAL_TAB_HEIGHT;
    auto* tab = m_tab_widget->tab(index);
    if (!tab || tab->is_pinned())
        return VERTICAL_TAB_HEIGHT;
    auto cells = m_tab_widget->split_sidebar_cells(*tab);
    if (cells.is_empty())
        return VERTICAL_TAB_HEIGHT;
    for (auto const& cell : cells) {
        if (cell.tab && cell.tab != tab && m_tab_widget->index_of(cell.tab) < index)
            return 0;
    }
    return split_box_height(m_tab_widget->split_sidebar_rows(*tab)) + (2 * SPLIT_BOX_MARGIN);
}

int TabBar::unpinned_height_before(int index) const
{
    int height = 0;
    for (int other = pinned_tab_count(); other < index && other < count(); ++other)
        height += split_height_of(other);
    return height;
}

// The box of the split the tab is in, where the first of its tabs would be.
QRect TabBar::split_box_rect(int index) const
{
    if (!m_tab_widget || tab_layout() != TabLayout::VerticalExpanded)
        return {};
    auto* tab = m_tab_widget->tab(index);
    if (!tab || tab->is_pinned())
        return {};
    auto cells = m_tab_widget->split_sidebar_cells(*tab);
    if (cells.is_empty())
        return {};
    auto first_index = index;
    for (auto const& cell : cells) {
        if (auto cell_index = m_tab_widget->index_of(cell.tab); cell_index >= 0)
            first_index = min(first_index, cell_index);
    }
    auto region = pinned_region();
    auto top = VERTICAL_TAB_BAR_END_ROOM + region.height + unpinned_height_before(first_index) - m_scroll_offset;
    QRect box { vertical_tabs_left(), top, vertical_bar_width(), split_box_height(m_tab_widget->split_sidebar_rows(*tab)) + (2 * SPLIT_BOX_MARGIN) };
    return box.adjusted(SPLIT_BOX_SIDE_MARGIN, SPLIT_BOX_MARGIN, -SPLIT_BOX_SIDE_MARGIN, -SPLIT_BOX_MARGIN);
}

bool TabWidget::sidebar_rows_place_window_controls() const
{
    if (use_native_macos_window_controls() || !m_toolbar || !toolbar_is_in_sidebar())
        return false;
    return m_sidebar_top_buttons.contains_slow(SIDEBAR_WINDOW_CONTROLS_ID) || m_toolbar->sidebar_button_ids().contains_slow(SIDEBAR_WINDOW_CONTROLS_ID);
}

// With everything in the sidebar, the window buttons show only in the row they were placed in.
bool TabWidget::sidebar_hides_window_controls() const
{
    return !use_native_macos_window_controls() && toolbar_is_in_sidebar() && !sidebar_rows_place_window_controls();
}

// Window buttons placed in one of the sidebar's rows are there whichever side the sidebar is on, and nowhere else with
// everything in the sidebar. Otherwise, Ladybird's rule decides.
Optional<bool> TabWidget::sidebar_holds_window_controls() const
{
    if (sidebar_rows_place_window_controls())
        return true;
    if (sidebar_hides_window_controls())
        return false;
    return {};
}

bool TabWidget::shows_all_tabs_button() const
{
    // Omit the All Tabs button from the sidebar; Ctrl+Shift+A still opens it.
    return m_show_all_tabs_button && m_tab_bar->tab_layout() == TabLayout::Horizontal;
}

}
