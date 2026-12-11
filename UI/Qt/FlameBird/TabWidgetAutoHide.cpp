/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// FlameBird: The sidebar and the toolbar that hide until the pointer reaches their edge of the window.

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

void TabWidget::set_autohide(bool sidebar, bool toolbar)
{
    if (m_autohide_sidebar == sidebar && m_autohide_toolbar == toolbar)
        return;

    m_autohide_sidebar = sidebar;
    m_autohide_toolbar = toolbar;
    m_autohidden_sidebar_revealed = false;
    m_autohidden_toolbar_revealed = false;
    m_autohidden_sidebar_animation->stop();
    m_autohidden_sidebar_progress = 0;
    m_autohidden_sidebar_idle_polls = 0;
    m_autohidden_toolbar_idle_polls = 0;

    if (m_autohide_sidebar || m_autohide_toolbar)
        m_autohide_poll_timer->start();
    else
        m_autohide_poll_timer->stop();

    rebuild_layout();
    update_vertical_tabs_content_overlay();
    update_autohidden_toolbar_overlay();
}

bool TabWidget::autohides_sidebar() const
{
    return m_autohide_sidebar && m_tab_bar_visible && m_vertical_tabs_enabled && m_vertical_tabs_expanded && !m_vertical_tabs_toggling;
}

// Only a toolbar that lies over the top of the page column can hide. In the sidebar, it hides along with the sidebar.
bool TabWidget::autohides_toolbar() const
{
    return m_autohide_toolbar && m_tab_bar_visible && m_toolbar_follows_page_column;
}

bool TabWidget::toolbar_should_be_visible() const
{
    if (!m_tab_bar_visible)
        return false;
    return !autohides_toolbar() || m_autohidden_toolbar_revealed;
}

void TabWidget::reveal_autohidden_sidebar()
{
    if (autohides_sidebar())
        set_autohidden_sidebar_revealed(true);
}

void TabWidget::reveal_autohidden_chrome_for_location_editing()
{
    if (autohides_toolbar())
        set_autohidden_toolbar_revealed(true);
    if (autohides_sidebar() && toolbar_is_in_sidebar())
        set_autohidden_sidebar_revealed(true);
}

// The chrome stays while something in it is being used: a menu or popover is open, a button is held, or it holds the
// focus, such as the address field while it is edited.
bool TabWidget::autohidden_chrome_is_in_use(QWidget const& chrome) const
{
    if (QApplication::activePopupWidget())
        return true;
    if (QGuiApplication::mouseButtons() != Qt::NoButton)
        return true;

    // NB: Popovers and the address field's floating panel are windows of their own, so this follows parents across
    //     windows rather than using isAncestorOf().
    auto belongs_to = [](QWidget const* widget, QWidget const& ancestor) {
        for (; widget; widget = widget->parentWidget()) {
            if (widget == &ancestor)
                return true;
        }
        return false;
    };

    if (belongs_to(QApplication::focusWidget(), chrome))
        return true;
    if (auto* active_window = QApplication::activeWindow(); active_window && active_window != window() && belongs_to(active_window, *this))
        return true;
    return false;
}

void TabWidget::update_autohide()
{
    if (!isVisible())
        return;

    auto cursor = mapFromGlobal(QCursor::pos());
    auto pointer_in_window = rect().contains(cursor);

    if (autohides_sidebar()) {
        if (!m_autohidden_sidebar_revealed) {
            auto at_edge = vertical_tabs_are_on_right()
                ? cursor.x() >= width() - AUTOHIDE_REVEAL_EDGE_SIZE && cursor.x() < width() + AUTOHIDE_REVEAL_OUTSIDE_SIZE
                : cursor.x() < AUTOHIDE_REVEAL_EDGE_SIZE && cursor.x() >= -AUTOHIDE_REVEAL_OUTSIDE_SIZE;
            auto within_height = cursor.y() >= 0 && cursor.y() < height();
            // NB: Over a page's own scrollbar or a menu the edge is still the sidebar's, unless a button is held, as
            //     while selecting text or dragging.
            if (within_height && at_edge && QGuiApplication::mouseButtons() == Qt::NoButton)
                set_autohidden_sidebar_revealed(true);
        } else {
            auto near_sidebar = m_vertical_tab_bar_column->geometry().adjusted(-AUTOHIDE_KEEP_MARGIN, -AUTOHIDE_FLOATING_MARGIN, AUTOHIDE_KEEP_MARGIN, AUTOHIDE_FLOATING_MARGIN).contains(cursor)
                || (vertical_tabs_are_on_right() ? cursor.x() >= width() - AUTOHIDE_REVEAL_EDGE_SIZE : cursor.x() < AUTOHIDE_REVEAL_EDGE_SIZE);
            if (near_sidebar || m_is_resizing_vertical_tabs || autohidden_chrome_is_in_use(*m_vertical_tab_bar_column))
                m_autohidden_sidebar_idle_polls = 0;
            else if (++m_autohidden_sidebar_idle_polls >= AUTOHIDE_IDLE_POLLS_BEFORE_HIDING)
                set_autohidden_sidebar_revealed(false);
        }
    } else if (m_autohidden_sidebar_revealed) {
        set_autohidden_sidebar_revealed(false);
    }

    if (autohides_toolbar()) {
        auto page_top_left = m_page_column->mapTo(this, QPoint());
        auto page_x_range_contains = [&](int x) { return x >= page_top_left.x() && x < page_top_left.x() + m_page_column->width(); };
        if (!m_autohidden_toolbar_revealed) {
            auto at_edge = cursor.y() >= page_top_left.y() && cursor.y() < page_top_left.y() + AUTOHIDE_REVEAL_EDGE_SIZE;
            if (pointer_in_window && at_edge && page_x_range_contains(cursor.x()))
                set_autohidden_toolbar_revealed(true);
        } else {
            auto near_toolbar = cursor.y() < m_toolbar->geometry().bottom() + AUTOHIDE_KEEP_MARGIN && page_x_range_contains(cursor.x());
            if (near_toolbar || autohidden_chrome_is_in_use(*m_toolbar))
                m_autohidden_toolbar_idle_polls = 0;
            else if (++m_autohidden_toolbar_idle_polls >= AUTOHIDE_IDLE_POLLS_BEFORE_HIDING)
                set_autohidden_toolbar_revealed(false);
        }
    } else if (m_autohidden_toolbar_revealed) {
        set_autohidden_toolbar_revealed(false);
    }
}

void TabWidget::set_autohidden_sidebar_revealed(bool revealed)
{
    m_autohidden_sidebar_idle_polls = 0;
    if (m_autohidden_sidebar_revealed == revealed)
        return;

    m_autohidden_sidebar_revealed = revealed;
    m_autohidden_sidebar_animation->stop();
    update_tab_chrome_visibility();
    update_vertical_tabs_resize_handle();
    place_toolbar_over_page_column();

    // The sidebar slides from wherever it is, so a reveal that changes its mind halfway turns around smoothly.
    auto target = revealed ? 1.0 : 0.0;
    auto duration = SystemAppearance::prefers_reduced_motion() ? Motion::INSTANT : (revealed ? Motion::BASE : Motion::FAST);
    if (duration == Motion::INSTANT) {
        m_autohidden_sidebar_progress = target;
        update_tab_chrome_visibility();
        update_vertical_tabs_overlay_geometry();
        update_vertical_tabs_resize_handle();
        update_vertical_tabs_content_overlay();
        return;
    }
    m_autohidden_sidebar_animation->setEasingCurve(revealed ? Motion::enter_easing() : Motion::exit_easing());
    m_autohidden_sidebar_animation->setDuration(qRound(duration * qAbs(target - m_autohidden_sidebar_progress)));
    m_autohidden_sidebar_animation->setStartValue(m_autohidden_sidebar_progress);
    m_autohidden_sidebar_animation->setEndValue(target);
    m_autohidden_sidebar_animation->start();
}

bool TabWidget::autohidden_sidebar_is_shown() const
{
    return m_autohidden_sidebar_revealed || m_autohidden_sidebar_progress > 0;
}

void TabWidget::set_autohidden_toolbar_revealed(bool revealed)
{
    m_autohidden_toolbar_idle_polls = 0;
    if (m_autohidden_toolbar_revealed == revealed)
        return;

    m_autohidden_toolbar_revealed = revealed;
    place_toolbar_over_page_column();
    if (revealed)
        m_toolbar->raise();
    // NB: The revealed sidebar stays above the toolbar.
    if (m_vertical_tab_bar_column->isVisible())
        m_vertical_tab_bar_column->raise();
    update_autohidden_toolbar_overlay();
}

// The page's own surface steps aside where the revealed toolbar lies over it.
void TabWidget::update_autohidden_toolbar_overlay()
{
    auto index = current_index();
    if (index < 0)
        return;
    auto* current = tab(index);
    if (!current || !current->is_loaded())
        return;

    int height = 0;
    if (autohides_toolbar() && m_autohidden_toolbar_revealed) {
        auto view_top = current->view().mapTo(this, QPoint()).y();
        height = max(0, m_toolbar->geometry().bottom() + 1 - view_top);
    }
    current->view().set_toolbar_overlay_height(height);
}

void TabWidget::initialize_autohide()
{
    m_autohide_poll_timer = new QTimer(this);
    m_autohide_poll_timer->setInterval(AUTOHIDE_POLL_INTERVAL_MS);
    connect(m_autohide_poll_timer, &QTimer::timeout, this, [this]() {
        update_autohide();
    });

    m_autohidden_sidebar_animation = new QVariantAnimation(this);
    connect(m_autohidden_sidebar_animation, &QVariantAnimation::valueChanged, this, [this](QVariant const& value) {
        m_autohidden_sidebar_progress = value.toReal();
        update_vertical_tabs_overlay_geometry();
        update_vertical_tabs_content_overlay();
    });
    connect(m_autohidden_sidebar_animation, &QVariantAnimation::finished, this, [this]() {
        // NB: The sidebar that slid out is hidden only now, so that it is seen leaving.
        update_tab_chrome_visibility();
        update_vertical_tabs_overlay_geometry();
        update_vertical_tabs_resize_handle();
        update_vertical_tabs_content_overlay();
    });
}

// The floating sidebar is a rounded card with a hairline edge, and the page shows past its corners.
void TabWidget::paint_floating_sidebar(QPainter& painter)
{
    auto const& chrome = Theme::chrome(*this);
    painter.setRenderHint(QPainter::Antialiasing);
    auto card = QRectF(m_vertical_tab_bar_column->rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    painter.setPen(QPen(chrome.divider, 1));
    painter.setBrush(chrome.sidebar);
    painter.drawRoundedRect(card, AUTOHIDE_FLOATING_RADIUS, AUTOHIDE_FLOATING_RADIUS);
    QPainterPath card_path;
    card_path.addRoundedRect(card, AUTOHIDE_FLOATING_RADIUS, AUTOHIDE_FLOATING_RADIUS);
    SpaceTheme::paint_tint(painter, card, m_space_colors, &card_path);
}

void TabWidget::set_sidebar_column_geometry(QRect chrome_rect)
{
    // The auto-hidden sidebar floats as a panel inset from the window's edges, and slides in from its side.
    if (autohides_sidebar()) {
        auto margin = AUTOHIDE_FLOATING_MARGIN;
        // On the right, the panel keeps clear of the page's scrollbar at the window's edge, so that the
        // scrollbar can still be dragged while the panel shows.
        auto edge_room = vertical_tabs_are_on_right() ? margin + AUTOHIDE_SCROLLBAR_ROOM : margin;
        chrome_rect = QRect {
            vertical_tabs_are_on_right() ? width() - chrome_rect.width() - edge_room : margin,
            margin,
            chrome_rect.width(),
            max(0, height() - (2 * margin)),
        };
        auto hidden_width = qRound((1 - m_autohidden_sidebar_progress) * (chrome_rect.width() + edge_room + 1));
        chrome_rect.translate(vertical_tabs_are_on_right() ? hidden_width : -hidden_width, 0);
    }
    m_vertical_tab_bar_column->setGeometry(chrome_rect);
    // The floating panel is cut to its rounded shape, so that nothing inside it shows past its corners.
    if (autohides_sidebar()) {
        QPainterPath shape;
        shape.addRoundedRect(QRectF(QPointF(), QSizeF(chrome_rect.size())), AUTOHIDE_FLOATING_RADIUS, AUTOHIDE_FLOATING_RADIUS);
        m_vertical_tab_bar_column->setMask(QRegion(shape.toFillPolygon().toPolygon()));
    } else if (!m_vertical_tab_bar_column->mask().isEmpty()) {
        m_vertical_tab_bar_column->clearMask();
    }
}

void TabWidget::update_sidebar_floating_view(int index)
{
    // The revealed auto-hidden sidebar floats over the page, which shows around it, rather than stepping
    // aside for it.
    auto floats_over_page = autohides_sidebar() && autohidden_sidebar_is_shown() && m_tab_bar->tab_layout() != TabLayout::Horizontal;
    auto* current_view = tab(index) && tab(index)->is_loaded() ? &tab(index)->view() : nullptr;
    auto* floating_view = floats_over_page ? current_view : nullptr;
    // NB: Of split tabs, the sidebar floats over all of them, as it may lie over any of them.
    Vector<QPointer<WebContentView>> split_views;
    if (floating_view) {
        for (auto* companion : split_companions(*tab(index))) {
            if (companion->is_loaded())
                split_views.append(&companion->view());
        }
    }
    if (m_sidebar_floating_view != floating_view || m_sidebar_floating_split_views != split_views) {
        if (m_sidebar_floating_view)
            m_sidebar_floating_view->remove_floating_surface(*m_vertical_tab_bar_column);
        for (auto const& view : m_sidebar_floating_split_views) {
            if (view)
                view->remove_floating_surface(*m_vertical_tab_bar_column);
        }
        if (floating_view)
            floating_view->add_floating_surface(*m_vertical_tab_bar_column);
        for (auto const& view : split_views)
            view->add_floating_surface(*m_vertical_tab_bar_column);
        m_sidebar_floating_view = floating_view;
        m_sidebar_floating_split_views = AK::move(split_views);
    }
}

}
