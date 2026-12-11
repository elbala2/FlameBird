/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// FlameBird: The bookmarks bar in the sidebar, which shows the current space's folders and files dragged tabs in them.

#include <AK/HashMap.h>
#include <AK/HashTable.h>
#include <LibWebView/Application.h>
#include <UI/Qt/Application.h>
#include <UI/Qt/BookmarkStore.h>
#include <UI/Qt/Bookmarks.h>
#include <UI/Qt/BookmarksBar.h>
#include <UI/Qt/FlameBird/BookmarksBarInternals.h>
#include <UI/Qt/BrowserWindow.h>
#include <UI/Qt/ChromeLayout.h>
#include <UI/Qt/ChromeStyle.h>
#if defined(USE_DIRECTX)
#    include <UI/Qt/FloatingSurfaceLayer.h>
#endif
#include <UI/Qt/HubConnection.h>
#include <UI/Qt/Icon.h>
#include <UI/Qt/Menu.h>
#include <UI/Qt/Motion.h>
#include <UI/Qt/Popover.h>
#include <UI/Qt/StringUtils.h>
#include <UI/Qt/SystemAppearance.h>
#include <UI/Qt/Tab.h>
#include <UI/Qt/Theme.h>
#include <UI/Qt/WindowToolbar.h>
#if defined(AK_OS_MACOS)
#    include <UI/Qt/MacWindow.h>
#endif
#include <QAction>
#include <QApplication>
#include <QCursor>
#include <QDynamicPropertyChangeEvent>
#include <QEvent>
#include <QFontMetricsF>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QStyle>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QTimer>
#include <QToolButton>
#include <QVariantAnimation>
#include <QWheelEvent>
#include <QWindow>
#include <QtMath>

namespace Ladybird {

using namespace FlameBird::BookmarksBarInternals;

static void for_each_bookmark_action(QList<QAction*> const& actions, Function<void(QAction&)> const& callback)
{
    for (auto* action : actions) {
        if (auto* menu = action->menu()) {
            for_each_bookmark_action(menu->actions(), callback);
            continue;
        }
        if (action->property("type").toString() == QStringLiteral("bookmark"))
            callback(*action);
    }
}

void BookmarksBar::set_root_folder(Optional<String> folder_id, Vector<String> space_folder_ids)
{
    if (m_root_folder_id == folder_id && m_space_folder_ids == space_folder_ids)
        return;
    m_root_folder_id = AK::move(folder_id);
    m_space_folder_ids = AK::move(space_folder_ids);
    rebuild();
}

void BookmarksBar::set_is_sidebar(bool is_sidebar)
{
    m_is_sidebar = is_sidebar;
    refresh_folder_entries();
}

// In the sidebar, a bookmark opens as its folder's own tab, or goes back to that tab if it is open already. An open one
// is marked with a dot before its title.
void BookmarksBar::refresh_folder_entries()
{
    if (!m_is_sidebar)
        return;
    auto* window = qobject_cast<BrowserWindow*>(this->window());
    if (!window)
        return;

    for_each_bookmark_action(actions(), [&](QAction& action) {
        auto id = action.property("id").toString();
        if (!action.property("flamebird_title").isValid()) {
            action.setProperty("flamebird_title", action.text());
            QObject::disconnect(&action, &QAction::triggered, nullptr, nullptr);
            QObject::connect(&action, &QAction::triggered, this, [this, id] {
                if (auto* window = qobject_cast<BrowserWindow*>(this->window()))
                    window->open_folder_entry(ak_string_from_qstring(id));
            });
        }
        auto title = action.property("flamebird_title").toString();
        auto id_string = ak_string_from_qstring(id);
        auto is_open = window->folder_entry_tab(id_string) != nullptr;
        action.setText(is_open ? QStringLiteral("\u25CF ") + title : title);
        auto font = action.font();
        font.setBold(is_open);
        action.setFont(font);
    });
}

QString BookmarksBar::tab_drop_folder_at(QPoint global_position) const
{
    if (!isVisible())
        return {};
    auto* button = as_if<QToolButton>(childAt(mapFromGlobal(global_position)));
    if (!button || !button->property(BOOKMARK_ITEM_PROPERTY).toBool() || !button->defaultAction() || !button->defaultAction()->menu())
        return {};
    return bookmark_item_id(*button->defaultAction());
}

void BookmarksBar::set_tab_drop_folder(QString const& folder_id)
{
    if (m_tab_drop_folder_id == folder_id)
        return;
    m_tab_drop_folder_id = folder_id;
    for (auto* action : actions()) {
        auto* button = as_if<QToolButton>(widgetForAction(action));
        if (!button || !button->property(BOOKMARK_ITEM_PROPERTY).toBool())
            continue;
        auto is_target = !folder_id.isEmpty() && action->menu() && bookmark_item_id(*action) == folder_id;
        if (button->property(BOOKMARK_DROP_TARGET_PROPERTY).toBool() != is_target) {
            button->setProperty(BOOKMARK_DROP_TARGET_PROPERTY, is_target);
            button->update();
        }
    }
}

}
