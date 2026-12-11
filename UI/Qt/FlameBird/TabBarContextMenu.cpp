/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// FlameBird: the tab's menu, which can also split the tab with another, or pin it to the space.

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

void TabBar::execute_tab_context_menu(Tab& tab, QPoint global_position)
{
    // The tab can be split with the selected one, or with another of its choosing, or unsplit.
    QPointer<QMenu> menu = tab.context_menu();
    QPointer<TabWidget> tab_widget = m_tab_widget;
    QPointer<Tab> tab_pointer = &tab;
    Vector<QPointer<QAction>> added;
    auto* first_action = menu->actions().value(0);
    auto insert = [&](QAction* action) {
        menu->insertAction(first_action, action);
        added.append(action);
    };
    if (m_tab_widget->is_split(tab)) {
        auto* action = new QAction("Remove from Split View", menu);
        connect(action, &QAction::triggered, this, [tab_widget, tab_pointer] {
            if (tab_widget && tab_pointer)
                tab_widget->unsplit_tab(*tab_pointer);
        });
        insert(action);
    } else if (auto* current = m_tab_widget->tab(currentIndex()); current && current != &tab && m_tab_widget->can_add_to_split(*current)) {
        auto* action = new QAction(m_tab_widget->is_split(*current) ? "Add to Split View" : "Split View with Current Tab", menu);
        QPointer<Tab> current_pointer = current;
        connect(action, &QAction::triggered, this, [tab_widget, tab_pointer, current_pointer] {
            if (!tab_widget || !tab_pointer || !current_pointer)
                return;
            // The current part is split along its longer side.
            auto edge = current_pointer->width() >= current_pointer->height() ? TabWidget::SplitEdge::Right : TabWidget::SplitEdge::Bottom;
            tab_widget->add_to_split(*current_pointer, *tab_pointer, edge);
        });
        insert(action);
    } else if (m_tab_widget->count() > 1) {
        auto* submenu = new QMenu("Split View With", menu);
        for (int index = 0; index < m_tab_widget->count() && submenu->actions().size() < 12; ++index) {
            auto* other = m_tab_widget->tab(index);
            if (!other || other == &tab || is_hidden_tab(index) || !m_tab_widget->can_add_to_split(*other))
                continue;
            auto title = tabText(index).isEmpty() ? QStringLiteral("New Tab") : tabText(index);
            auto* action = submenu->addAction(tabIcon(index), QFontMetrics(submenu->font()).elidedText(title, Qt::ElideRight, 260));
            QPointer<Tab> other_pointer = other;
            connect(action, &QAction::triggered, this, [tab_widget, tab_pointer, other_pointer] {
                if (tab_widget && tab_pointer && other_pointer)
                    tab_widget->split_tabs(*tab_pointer, *other_pointer);
            });
        }
        insert(submenu->menuAction());
    }
    // A tab can be pinned to the space, as a bookmark at the top of the space's folders.
    if (auto* window = qobject_cast<BrowserWindow*>(this->window()); window && window->can_pin_tab_to_space(tab)) {
        auto* action = new QAction("Pin Tab to Space", menu);
        QPointer<BrowserWindow> window_pointer = window;
        connect(action, &QAction::triggered, this, [window_pointer, tab_pointer] {
            if (window_pointer && tab_pointer)
                window_pointer->pin_tab_to_space(*tab_pointer);
        });
        insert(action);
    }
    if (!added.is_empty()) {
        auto* separator = new QAction(menu);
        separator->setSeparator(true);
        insert(separator);
    }

    execute_context_menu(*menu, global_position);

    for (auto& action : added) {
        if (!action)
            continue;
        if (menu)
            menu->removeAction(action);
        if (auto* submenu = action->menu())
            submenu->deleteLater();
        else
            action->deleteLater();
    }
}

}
