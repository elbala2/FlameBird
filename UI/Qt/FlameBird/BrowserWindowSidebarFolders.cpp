/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// FlameBird: The tabs of the sidebar's folders, which are bookmarks, and the tabs parked while their space or folder is away.

#include <AK/TemporaryChange.h>
#include <AK/Platform.h>
#include <AK/StdLibExtras.h>
#include <AK/TypeCasts.h>
#include <AK/Vector.h>
#include <LibCore/BrowserVersion.h>
#include <LibCore/EventLoop.h>
#include <LibWebView/Application.h>
#include <LibWebView/HistoryStore.h>
#include <LibWebView/URL.h>
#include <UI/Qt/Application.h>
#include <AK/ScopeGuard.h>
#include <UI/Qt/BackgroundTabLoader.h>
#include <UI/Qt/BookmarkStore.h>
#include <UI/Qt/BookmarksBar.h>
#include <UI/Qt/FlameBird/CommandBar.h>
#include <UI/Qt/FlameBird/CustomizeSidebar.h>
#include <LibURL/InternalURLs.h>
#include <UI/Qt/FlameBird/SidebarButtons.h>
#include <UI/Qt/FlameBird/SpaceColorPicker.h>
#include <UI/Qt/FlameBird/SpaceStore.h>
#include <UI/Qt/FlameBird/SpaceTheme.h>
#include <UI/Qt/BrowserWindow.h>
#include <UI/Qt/FlameBird/SidebarFolders.h>
#include <UI/Qt/FlameBird/SpaceEditor.h>
#include <UI/Qt/FlameBird/SpaceIcons.h>
#include <UI/Qt/ChromeLayout.h>
#include <UI/Qt/ChromeStyle.h>
#include <UI/Qt/DevToolsBanner.h>
#include <UI/Qt/HubConnection.h>
#include <UI/Qt/Icon.h>
#include <UI/Qt/LadybirdButton.h>
#include <UI/Qt/Menu.h>
#include <UI/Qt/Motion.h>
#include <UI/Qt/Popover.h>
#include <UI/Qt/RemoteDownloads.h>
#include <UI/Qt/SessionStore.h>
#include <UI/Qt/StringUtils.h>
#include <UI/Qt/SystemAppearance.h>
#if defined(AK_OS_MACOS)
#    include <UI/Qt/MacWindow.h>
#endif
#include <UI/Qt/TabBar.h>
#include <UI/Qt/Theme.h>
#include <UI/Qt/WebContentView.h>
#include <UI/Qt/WheelInput.h>
#include <UI/Qt/WindowControlButton.h>
#include <QAbstractButton>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QColorDialog>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFocusEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPlatformSurfaceEvent>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScreen>
#include <QShortcut>
#include <QSurfaceFormat>
#include <QTabBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>
#include <QWindow>
#if defined(AK_OS_WINDOWS)
#    include <AK/Windows.h>
#    include <dwmapi.h>
#endif

namespace Ladybird {

// A tab dropped on a sidebar folder becomes a bookmark in that folder, whose open page it stays. It leaves
// the tab strip while another tab is selected, as Zen's folders keep their tabs.
void BrowserWindow::file_tab_in_folder(Tab& tab, String const& folder_id)
{
    auto folder = Application::bookmark_store().find_item_by_id(folder_id);
    if (!folder.has_value() || !folder->is_folder())
        return;
    file_tab_in_folder_at(tab, folder_id, folder->folder().children.size());
}

void BrowserWindow::unpin_folder_entry(String const& bookmark_id)
{
    auto& store = Application::bookmark_store();
    auto item = store.find_item_by_id(bookmark_id);
    if (!item.has_value() || !item->is_bookmark())
        return;
    auto* tab = folder_entry_tab(bookmark_id);
    if (tab) {
        m_folder_tabs.remove(bookmark_id);
        tab->set_folder_entry_id({});
        if (tab_index(tab) < 0)
            unpark_folder_tab(*tab);
    } else {
        tab = &new_tab_from_url(item->bookmark().url, Web::HTML::ActivateTab::Yes, TabLocation::end());
    }
    store.remove_item(bookmark_id);
    if (tab && tab_index(tab) >= 0)
        m_tabs_container->set_current_tab(tab);
    folder_entries_changed();
}

void BrowserWindow::file_tab_in_folder_at(Tab& tab, Optional<String> const& folder_id, size_t index)
{
    if (tab.is_pinned() || tab_index(&tab) < 0)
        return;

    auto& store = Application::bookmark_store();
    auto target_folder_id = folder_id.has_value() ? Optional<String const&> { *folder_id } : Optional<String const&> {};

    // A tab that already is a folder's entry moves to its new folder with its bookmark.
    if (auto const& entry_id = tab.folder_entry_id(); entry_id.has_value() && store.find_item_by_id(*entry_id).has_value()) {
        store.move_item(*entry_id, target_folder_id, index);
    } else {
        auto url = tab.url();
        auto title = tab.title().isEmpty() ? Optional<String> {} : Optional<String> { ak_string_from_qstring(tab.title()) };
        auto favicon_hash = tab.is_loaded() ? tab.view().favicon_hash() : Optional<String> {};
        auto id = store.add_bookmark(AK::move(url), AK::move(title), AK::move(favicon_hash), target_folder_id);
        // The bookmark is added at the end, and moves to its place.
        store.move_item(id, target_folder_id, index);
        tab.set_folder_entry_id(id);
        m_folder_tabs.set(id, &tab);
    }

    if (&tab == m_current_tab) {
        // The selection moves on to a neighbouring tab, and the filed tab is parked once it is no longer selected.
        auto index = tab_index(&tab);
        if (m_tabs_container->count() == 1)
            create_space_placeholder_tab();
        else
            m_tabs_container->set_current_index(index + 1 < m_tabs_container->count() ? index + 1 : index - 1);
    } else {
        park_folder_tab(tab);
    }
    folder_entries_changed();
}

void BrowserWindow::open_folder_entry(String const& bookmark_id)
{
    if (auto* tab = folder_entry_tab(bookmark_id)) {
        if (tab_index(tab) >= 0)
            m_tabs_container->set_current_tab(tab);
        else
            unpark_folder_tab(*tab);
        tab->view().setFocus();
        return;
    }

    auto item = Application::bookmark_store().find_item_by_id(bookmark_id);
    if (!item.has_value() || !item->is_bookmark())
        return;
    auto& tab = new_tab_from_url(item->bookmark().url, Web::HTML::ActivateTab::Yes, TabLocation::end());
    tab.set_folder_entry_id(bookmark_id);
    m_folder_tabs.set(bookmark_id, &tab);
    folder_entries_changed();
}

void BrowserWindow::close_folder_entry(String const& bookmark_id)
{
    auto* tab = folder_entry_tab(bookmark_id);
    if (!tab)
        return;
    m_folder_tabs.remove(bookmark_id);
    tab->set_folder_entry_id({});
    if (auto index = tab_index(tab); index >= 0) {
        // The window stays open with a new tab, rather than closing with its last one.
        if (m_tabs_container->count() == 1)
            create_space_placeholder_tab();
        definitely_close_tab(tab_index(tab));
    } else {
        tab->deleteLater();
    }
    folder_entries_changed();
}

Tab* BrowserWindow::folder_entry_tab(StringView bookmark_id) const
{
    for (auto const& [id, tab] : m_folder_tabs) {
        if (id == bookmark_id)
            return tab.data();
    }
    return nullptr;
}

void BrowserWindow::prune_folder_entries()
{
    auto& store = Application::bookmark_store();
    Vector<String> gone;
    for (auto const& [id, tab] : m_folder_tabs) {
        if (!tab || !store.find_item_by_id(id).has_value())
            gone.append(id);
    }
    for (auto const& id : gone) {
        auto tab = m_folder_tabs.take(id).value_or(nullptr);
        if (!tab)
            continue;
        tab->set_folder_entry_id({});
        if (tab_index(tab) < 0) {
            unpark_folder_tab(*tab);
        }
    }
}

bool BrowserWindow::park_tab(Tab& tab)
{
    auto index = tab_index(&tab);
    if (index < 0 || &tab == m_current_tab || m_tabs_container->count() <= 1)
        return false;

    if (!m_parked_folder_tabs) {
        m_parked_folder_tabs = new QWidget(this);
        m_parked_folder_tabs->setObjectName("FlameBirdParkedTabs");
        m_parked_folder_tabs->hide();
    }

    // NB: An essential's page is kept by its session row, which the tab gives up while it is parked.
    if (tab.is_pinned())
        tab.set_pinned_url(tab.pinned_url());

    if (tab.is_loaded())
        tab.view().prepare_for_window_move();
    uninitialize_tab(&tab);
    // NB: The session store forgets the tab while it is out of the strip; its folder or space remembers its page.
    if (auto session_tab_id = tab.session_tab_id(); session_tab_id.has_value()) {
        session().tab_detached(*session_tab_id);
        tab.clear_session_tab_id();
    }
    m_tabs_container->take_tab(index);
    tab.setParent(m_parked_folder_tabs);
    tab.hide();
    sync_session_tab_order();
    return true;
}

void BrowserWindow::restore_parked_tab(Tab& tab, bool select)
{
    if (tab_index(&tab) >= 0)
        return;
    auto pinned_url = tab.is_pinned() ? tab.pinned_url() : Optional<URL::URL> {};
    {
        TemporaryChange restoring_unselected { m_restoring_unselected_tab, !select };
        adopt_tab(tab, m_tabs_container->count());
    }
    // NB: A tab that comes back unselected stays hidden, as the strip shows only its current tab. Shown, its page
    //     would lie over the current one and over the sidebar that floats above it.
    if (select || &tab == m_current_tab)
        tab.show();
    if (pinned_url.has_value())
        tab.set_pinned_url(pinned_url);
}

void BrowserWindow::park_folder_tab(Tab& tab)
{
    if (park_tab(tab))
        folder_entries_changed();
}

void BrowserWindow::unpark_folder_tab(Tab& tab)
{
    restore_parked_tab(tab);
    folder_entries_changed();
}

void BrowserWindow::folder_entries_changed()
{
    m_tabs_container->sidebar_bookmarks_bar().refresh_folder_entries();
    m_tabs_container->tab_bar()->sidebar_folders().update();
}

}
