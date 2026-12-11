/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// FlameBird: The window's spaces and their essentials, and the tabs pinned to a space.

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
#include <LibURL/Parser.h>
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

// The space's top level, where the pinned tabs go: the space's own folder.
static Optional<String> space_top_level_folder_id(BrowserWindow const& window)
{
    return window.tab_widget().tab_bar()->sidebar_folders().root_folder_id();
}

bool BrowserWindow::can_pin_tab_to_space(Tab const& tab) const
{
    if (tab.is_pinned() || m_is_popup_window == IsPopupWindow::Yes || is_private() == WebView::IsPrivate::Yes)
        return false;
    if (m_tabs_container->tab_bar()->tab_layout() == TabLayout::Horizontal)
        return false;
    // A tab that already is a bookmark of the space's top level is pinned.
    if (auto const& entry_id = tab.folder_entry_id(); entry_id.has_value()) {
        auto& store = Application::bookmark_store();
        auto top_level = space_top_level_folder_id(*this);
        auto folder = top_level.has_value() ? store.find_item_by_id(*top_level) : Optional<BookmarkItem const&> {};
        auto const& siblings = folder.has_value() && folder->is_folder() ? folder->folder().children : store.root_items();
        if (any_of(siblings, [&](auto const& item) { return item.id == *entry_id; }))
            return false;
    }
    return true;
}

void BrowserWindow::pin_tab_to_space(Tab& tab)
{
    if (!can_pin_tab_to_space(tab))
        return;
    auto& store = Application::bookmark_store();
    auto top_level = space_top_level_folder_id(*this);
    if (top_level.has_value()) {
        auto folder = store.find_item_by_id(*top_level);
        if (!folder.has_value() || !folder->is_folder())
            top_level = {};
    }
    // The pinned tabs come first, in the order they were pinned, before the space's folders.
    auto const& siblings = top_level.has_value() ? store.find_item_by_id(*top_level)->folder().children : store.root_items();
    size_t index = 0;
    while (index < siblings.size() && siblings[index].is_bookmark())
        ++index;
    // The folders' list shows the pinned tabs, so it is shown.
    if (auto settings = Application::settings().tab_settings(); !settings.show_sidebar_folders) {
        settings.show_sidebar_folders = true;
        Application::settings().set_tab_settings(settings);
    }
    file_tab_in_folder_at(tab, top_level, index);
}

void BrowserWindow::close_essential(Tab& tab)
{
    if (!tab.is_pinned() || tab_index(&tab) < 0 || !tab.is_loaded())
        return;
    cancel_window_close_preflight();

    // The selection moves off the essential first: to the first plain tab, or else to a new one.
    if (&tab == m_current_tab) {
        if (pinned_tab_count() < m_tabs_container->count())
            activate_first_unpinned_tab();
        else
            create_space_placeholder_tab();
        if (&tab == m_current_tab)
            return;
    }

    // The page goes, rather than being kept for later as a discarded tab is, and the essential starts again on its own
    // page once it is selected.
    auto index = tab_index(&tab);
    auto url = tab.pinned_url().value_or(tab.url());
    auto entry = history_entry_for_url(url);
    DeferredTab deferred_tab {
        .session_tab_id = tab.session_tab_id(),
        .url = url,
        .title = tab.title().isEmpty() && entry.has_value() && entry->title.has_value() ? qstring_from_ak_string(*entry->title) : tab.title(),
        .favicon = tab.favicon().isNull() ? favicon_for_unloaded_tab(url, entry) : tab.favicon(),
        .history = {},
        .discarded_tab_state_id = {},
        .first_load = url,
    };
    auto* closed_tab = new Tab(this, AK::move(deferred_tab));
    closed_tab->set_pinned(true);
    closed_tab->set_pinned_url(tab.pinned_url());
    closed_tab->set_essential_id(tab.essential_id());
    for (auto& background_tab : m_background_tabs_from_current_tab) {
        if (background_tab == &tab)
            background_tab = closed_tab;
    }
    for (int i = 0; i < m_tabs_container->count(); ++i) {
        if (auto* other_tab = m_tabs_container->tab(i))
            other_tab->did_replace_tab(tab, *closed_tab);
    }
    // NB: The session keeps the essential's row, which the stand-in takes over.
    tab.clear_session_tab_id();
    uninitialize_tab(&tab);
    m_tabs_container->replace_tab(index, closed_tab);
    initialize_tab(closed_tab);
    tab_title_changed(index, closed_tab->title());
    tab_favicon_changed(index, closed_tab->favicon());
    tab.deleteLater();
    m_tabs_container->tab_bar()->update();
}

String BrowserWindow::current_space_id() const
{
    auto& store = Application::space_store();
    if (!m_current_space_id.is_empty() && store.find(m_current_space_id).has_value())
        return m_current_space_id;
    return store.current_space_id();
}

// A new tab that was never used isn't worth keeping: a space without tabs shows its welcome page instead.
static bool is_untouched_new_tab_url(URL::URL const& url)
{
    return url.scheme() == "about"sv && (url.serialize_path() == "newtab"sv || url.serialize_path() == "blank"sv);
}

static bool is_untouched_new_tab(Tab const& tab)
{
    return !tab.is_pinned() && !tab.folder_entry_id().has_value() && is_untouched_new_tab_url(tab.url());
}

static Vector<SavedSpaceTab> saved_space_tabs(Vector<QPointer<Tab>> const& tabs)
{
    Vector<SavedSpaceTab> saved;
    for (auto const& tab : tabs) {
        if (!tab || is_untouched_new_tab(*tab))
            continue;
        saved.append({
            .url = tab->url(),
            .title = tab->title().isEmpty() ? Optional<String> {} : Optional<String> { ak_string_from_qstring(tab->title()) },
            .pinned = tab->is_pinned(),
            .pinned_url = tab->is_pinned() ? tab->pinned_url() : Optional<URL::URL> {},
        });
    }
    return saved;
}

void BrowserWindow::switch_to_space(String const& space_id)
{
    auto& store = Application::space_store();
    auto target = store.find(space_id);
    auto leaving = current_space_id();
    if (!target.has_value() || leaving == space_id)
        return;
    // NB: The target's saved tabs are copied, as the store changes below.
    auto target_saved_tabs = target->tabs;
    m_tabs_container->begin_space_change();
    auto direction = static_cast<int>(store.index_of(space_id).value_or(0)) - static_cast<int>(store.index_of(leaving).value_or(0));

    Vector<QPointer<Tab>> leaving_tabs;
    Vector<QPointer<Tab>> leaving_folder_tabs;
    Vector<QPointer<Tab>> leaving_untouched_tabs;
    for (int index = 0; index < m_tabs_container->count(); ++index) {
        auto* tab = m_tabs_container->tab(index);
        // NB: The welcome page of the space being left goes once the target's tab is selected.
        if (tab->is_space_placeholder())
            continue;
        if (is_untouched_new_tab(*tab))
            leaving_untouched_tabs.append(tab);
        else if (tab->folder_entry_id().has_value())
            leaving_folder_tabs.append(tab);
        else
            leaving_tabs.append(tab);
    }
    if (is_private() == WebView::IsPrivate::No)
        store.set_saved_tabs(leaving, saved_space_tabs(leaving_tabs));

    m_current_space_id = space_id;
    if (is_private() == WebView::IsPrivate::No)
        store.set_current_space_id(space_id);

    // The target's tabs come in before the others leave, so the strip is never empty.
    Tab* tab_to_select = nullptr;
    auto choose = [&](Tab& tab) {
        if (!tab_to_select || (tab_to_select->is_pinned() && !tab.is_pinned()))
            tab_to_select = &tab;
    };
    auto parked = m_space_parked_tabs.take(space_id).value_or({});
    for (auto& tab : parked) {
        if (!tab)
            continue;
        // NB: The tabs come back unselected, so that only the one chosen below loads, if it waits to.
        restore_parked_tab(*tab, false);
        choose(*tab);
    }
    if (!tab_to_select) {
        auto has_essentials_folder = target->essentials_folder_id.has_value();
        for (auto const& saved : target_saved_tabs) {
            // The essentials come back from their folder, below.
            if (saved.pinned && has_essentials_folder)
                continue;
            if (!saved.pinned && is_untouched_new_tab_url(saved.url))
                continue;
            auto& tab = create_deferred_tab(saved.url, TabLocation::end());
            if (saved.pinned) {
                pin_tab(tab);
                if (saved.pinned_url.has_value())
                    tab.set_pinned_url(saved.pinned_url);
            }
            choose(tab);
        }
    }
    if (!tab_to_select)
        tab_to_select = &create_space_placeholder_tab();
    m_tabs_container->set_current_tab(tab_to_select);

    // NB: The essentials of the space being left go with its other tabs, and those of the target come in.
    m_essentials_are_ready = true;

    Vector<QPointer<Tab>> parked_now;
    for (auto& tab : leaving_tabs) {
        if (tab && park_tab(*tab))
            parked_now.append(tab);
    }
    m_space_parked_tabs.set(leaving, AK::move(parked_now));
    for (auto& tab : leaving_folder_tabs) {
        if (tab)
            park_tab(*tab);
    }
    for (auto& tab : leaving_untouched_tabs) {
        if (!tab || tab == m_current_tab)
            continue;
        if (auto index = tab_index(tab); index >= 0 && m_tabs_container->count() > 1)
            close_tab_without_keeping_it(index);
    }

    spaces_changed();
    m_tabs_container->animate_space_change(direction);
}

void BrowserWindow::switch_to_adjacent_space(int direction)
{
    auto const& spaces = Application::space_store().spaces();
    if (spaces.size() < 2)
        return;
    auto index = Application::space_store().index_of(current_space_id()).value_or(0);
    auto next = (static_cast<int>(index) + direction + static_cast<int>(spaces.size())) % static_cast<int>(spaces.size());
    switch_to_space(spaces[next].id);
}

static String space_icon_for(QString const& name)
{
    auto trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return "?"_string;
    // NB: The first character can be an emoji, which takes two UTF-16 units.
    auto first = trimmed.at(0).isHighSurrogate() && trimmed.size() > 1 ? trimmed.left(2) : trimmed.left(1).toUpper();
    return ak_string_from_qstring(first);
}

static Vector<QColor> space_colors_of(Space const& space)
{
    Vector<QColor> colors;
    for (auto const& hex : space.colors) {
        auto color = SpaceTheme::color_from_hex(qstring_from_ak_string(hex));
        if (color.isValid())
            colors.append(color);
    }
    return colors;
}

static Vector<String> space_color_hexes(Vector<QColor> const& colors)
{
    Vector<String> hexes;
    for (auto const& color : colors)
        hexes.append(ak_string_from_qstring(SpaceTheme::hex_from_color(color)));
    return hexes;
}

// A new space asks for its name, its icon and its theme at once.
void BrowserWindow::create_space()
{
    SpaceEditor editor(this, SpaceEditor::Mode::Create, {}, {}, {});
    if (editor.exec() != QDialog::Accepted || editor.name().isEmpty())
        return;

    auto ak_name = ak_string_from_qstring(editor.name());
    auto icon = editor.icon().isEmpty() ? space_icon_for(editor.name()) : ak_string_from_qstring(editor.icon());
    auto folder_id = Application::bookmark_store().add_folder(ak_name);
    auto id = Application::space_store().add_space(ak_name, AK::move(icon), folder_id);
    Application::space_store().set_colors(id, space_color_hexes(editor.colors()));
    Application::the().spaces_changed();
    switch_to_space(id);
    if (editor.wants_custom_colors())
        choose_space_colors(id);
}

void BrowserWindow::edit_space(String const& space_id)
{
    auto space = Application::space_store().find(space_id);
    if (!space.has_value())
        return;
    auto folder_id = space->folder_id;
    SpaceEditor editor(this, SpaceEditor::Mode::Edit, qstring_from_ak_string(space->name), qstring_from_ak_string(space->icon), space_colors_of(*space));
    if (editor.exec() != QDialog::Accepted || editor.name().isEmpty())
        return;

    auto name = ak_string_from_qstring(editor.name());
    auto icon = editor.icon().isEmpty() ? space_icon_for(editor.name()) : ak_string_from_qstring(editor.icon());
    Application::space_store().rename_space(space_id, name, AK::move(icon));
    Application::space_store().set_colors(space_id, space_color_hexes(editor.colors()));
    if (folder_id.has_value() && Application::bookmark_store().find_item_by_id(*folder_id).has_value())
        Application::bookmark_store().edit_folder(*folder_id, name);
    Application::the().spaces_changed();
    if (editor.wants_custom_colors())
        choose_space_colors(space_id);
}

void BrowserWindow::fill_space_menu(QMenu& menu)
{
    menu.clear();
    QPointer<BrowserWindow> window_pointer = this;
    auto current_id = current_space_id();
    auto text = Theme::chrome_palette(*this).color(QPalette::ButtonText);
    for (auto const& space : Application::space_store().spaces()) {
        auto* action = menu.addAction(space_icon(space, text, 16, devicePixelRatioF()), qstring_from_ak_string(space.name), [window_pointer, id = space.id] {
            if (window_pointer)
                window_pointer->switch_to_space(id);
        });
        action->setCheckable(true);
        action->setChecked(space.id == current_id);
    }
    menu.addSeparator();
    menu.addAction("New Space…", [window_pointer] {
        if (window_pointer)
            window_pointer->create_space();
    });
    menu.addAction("Edit Space…", [window_pointer, current_id] {
        if (window_pointer)
            window_pointer->edit_space(current_id);
    });
    menu.addAction("Theme Colors…", [window_pointer, current_id] {
        if (window_pointer)
            window_pointer->choose_space_colors(current_id);
    });
}

void BrowserWindow::rename_space(String const& space_id)
{
    edit_space(space_id);
}

void BrowserWindow::set_space_icon(String const& space_id, String icon)
{
    auto space = Application::space_store().find(space_id);
    if (!space.has_value())
        return;
    auto name = space->name;
    Application::space_store().rename_space(space_id, AK::move(name), AK::move(icon));
    Application::the().spaces_changed();
}

void BrowserWindow::choose_space_icon(String const& space_id)
{
    edit_space(space_id);
}

void BrowserWindow::set_space_colors(String const& space_id, Vector<String> colors)
{
    Application::space_store().set_colors(space_id, AK::move(colors));
    Application::the().spaces_changed();
}

void BrowserWindow::choose_space_colors(String const& space_id)
{
    auto space = Application::space_store().find(space_id);
    if (!space.has_value())
        return;

    auto original_colors = space->colors;
    Vector<QColor> colors;
    for (auto const& hex : original_colors) {
        auto color = SpaceTheme::color_from_hex(qstring_from_ak_string(hex));
        if (color.isValid())
            colors.append(color);
    }

    // The picker floats by the pointer, which has just chosen it from a menu, and applies each change live.
    auto* picker = new SpaceColorPicker(this, qstring_from_ak_string(space->name), AK::move(colors));
    picker->setAttribute(Qt::WA_DeleteOnClose);
    picker->update_chrome_style(Theme::chrome_palette(*this));
    picker->on_change = [this, space_id](Vector<QColor> const& colors) {
        Vector<String> hexes;
        for (auto const& color : colors)
            hexes.append(ak_string_from_qstring(SpaceTheme::hex_from_color(color)));
        set_space_colors(space_id, AK::move(hexes));
    };
    picker->on_cancel = [this, space_id, original_colors = AK::move(original_colors)]() mutable {
        set_space_colors(space_id, original_colors);
    };
    picker->card().layout()->activate();
    picker->adjustSize();
    auto cursor = QCursor::pos();
    auto available = screen() ? screen()->availableGeometry() : QRect(cursor, picker->size());
    auto top_left = cursor - QPoint(picker->width() / 2, 12);
    top_left.setX(clamp(top_left.x(), available.left(), max(available.left(), available.right() - picker->width())));
    top_left.setY(clamp(top_left.y(), available.top(), max(available.top(), available.bottom() - picker->height())));
    picker->set_anchor_point(cursor);
    picker->move(top_left);
    picker->show();
    picker->setFocus();
}

void BrowserWindow::delete_space(String const& space_id)
{
    auto& store = Application::space_store();
    auto space = store.find(space_id);
    if (!space.has_value() || store.spaces().size() <= 1)
        return;

    auto answer = QMessageBox::question(this, "Delete space",
        qformatted("Delete the space \"{}\" and close its tabs? Its bookmark folder is kept.", space->name));
    if (answer != QMessageBox::Yes)
        return;

    if (current_space_id() == space_id)
        switch_to_adjacent_space(1);

    for (auto& tab : m_space_parked_tabs.take(space_id).value_or({})) {
        if (tab)
            tab->deleteLater();
    }
    store.remove_space(space_id);
    Application::the().spaces_changed();
}

Optional<String> BrowserWindow::essentials_folder_id()
{
    auto& space_store = Application::space_store();
    auto& bookmark_store = Application::bookmark_store();
    auto space = space_store.find(current_space_id());
    if (!space.has_value())
        return {};
    if (space->essentials_folder_id.has_value()) {
        if (auto folder = bookmark_store.find_item_by_id(*space->essentials_folder_id); folder.has_value() && folder->is_folder())
            return space->essentials_folder_id;
    }

    // Every space keeps its essentials in a folder inside its own bookmark folder.
    auto space_id = space->id;
    Optional<String> parent_id;
    if (space->folder_id.has_value() && bookmark_store.find_item_by_id(*space->folder_id).has_value())
        parent_id = space->folder_id;
    auto was_syncing = m_is_syncing_essentials;
    m_is_syncing_essentials = true;
    auto folder_id = bookmark_store.add_folder("Essentials"_string, parent_id.has_value() ? Optional<String const&> { *parent_id } : Optional<String const&> {});
    m_is_syncing_essentials = was_syncing;
    space_store.set_essentials_folder_id(space_id, folder_id);
    Application::the().spaces_changed();
    return folder_id;
}

void BrowserWindow::sync_essentials()
{
    if (m_is_syncing_essentials || !m_essentials_are_ready || is_private() == WebView::IsPrivate::Yes || m_is_popup_window == IsPopupWindow::Yes)
        return;
    m_is_syncing_essentials = true;
    ScopeGuard done = [this] { m_is_syncing_essentials = false; };

    auto folder_id = essentials_folder_id();
    if (!folder_id.has_value())
        return;
    auto& store = Application::bookmark_store();
    auto folder = store.find_item_by_id(*folder_id);
    if (!folder.has_value() || !folder->is_folder())
        return;

    struct Essential {
        String id;
        URL::URL url;
        Optional<String> title;
    };
    Vector<Essential> essentials;
    for (auto const& child : folder->folder().children) {
        if (child.is_bookmark())
            essentials.append({ child.id, child.bookmark().url, child.bookmark().title });
    }
    auto find_essential = [&](StringView id) {
        return essentials.find_if([&](auto const& essential) { return essential.id == id; }) != essentials.end();
    };

    Vector<QPointer<Tab>> pinned_tabs;
    for (int index = 0; index < m_tabs_container->count(); ++index) {
        if (auto* tab = m_tabs_container->tab(index); tab && tab->is_pinned())
            pinned_tabs.append(tab);
    }

    // A pinned tab whose bookmark was removed is no longer an essential.
    HashTable<String> linked;
    for (auto& tab : pinned_tabs) {
        if (!tab || !tab->essential_id().has_value())
            continue;
        if (find_essential(*tab->essential_id())) {
            linked.set(*tab->essential_id());
            continue;
        }
        tab->set_essential_id({});
        unpin_tab(*tab);
    }

    // A pinned tab without a bookmark, as one restored from an earlier session, takes the bookmark of its page, or a
    // new one. One whose page is already another essential's is a duplicate, and closes.
    Vector<QPointer<Tab>> duplicates;
    for (auto& tab : pinned_tabs) {
        if (!tab || !tab->is_pinned() || tab->essential_id().has_value())
            continue;
        auto page = tab->pinned_url().value_or(tab->url());
        auto match = essentials.find_if([&](auto const& essential) { return essential.url.equals(page, URL::ExcludeFragment::Yes); });
        if (match != essentials.end() && !linked.contains(match->id)) {
            tab->set_essential_id(match->id);
            linked.set(match->id);
            continue;
        }
        if (match != essentials.end()) {
            duplicates.append(tab);
            continue;
        }
        auto title = tab->title().isEmpty() ? Optional<String> {} : Optional<String> { ak_string_from_qstring(tab->title()) };
        auto id = store.add_bookmark(page, AK::move(title), {}, *folder_id);
        tab->set_essential_id(id);
        linked.set(id);
    }
    for (auto& tab : duplicates) {
        if (tab && m_tabs_container->count() > 1) {
            if (auto index = tab_index(tab); index >= 0)
                close_tab_without_keeping_it(index);
        }
    }

    // A bookmark that was added to the folder, or whose tab is gone, gets a pinned tab, which loads once selected.
    for (auto const& essential : essentials) {
        if (linked.contains(essential.id))
            continue;
        auto& tab = create_deferred_tab(essential.url, TabLocation::end());
        tab.set_essential_id(essential.id);
        pin_tab(tab);
    }
    m_tabs_container->tab_bar()->update();
}

void BrowserWindow::spaces_changed()
{
    // A space's folder can go missing, as when it was deleted; it comes back so that the space never shows another's.
    Application::the().ensure_space_bookmark_folders();

    auto& store = Application::space_store();
    auto space = store.find(current_space_id());
    auto folder_id = space.has_value() ? space->folder_id : Optional<String> {};
    m_tabs_container->sidebar_bookmarks_bar().set_root_folder(folder_id, store.space_folder_ids());
    m_tabs_container->bookmarks_bar().set_root_folder(folder_id, store.space_folder_ids());
    m_tabs_container->tab_bar()->sidebar_folders().set_root_folder(folder_id, store.space_folder_ids());
    m_tabs_container->update_space_switcher();

    // NB: This first runs once the window's restored tabs are in, which the essentials are matched to.
    m_essentials_are_ready = true;
    sync_essentials();
}

// The essential remembers the page it was pinned with, as a bookmark in its space's essentials folder.
void BrowserWindow::did_pin_essential(Tab& tab)
{
    if (!m_is_syncing_essentials && is_private() == WebView::IsPrivate::No && !tab.essential_id().has_value()) {
        if (auto folder_id = essentials_folder_id(); folder_id.has_value()) {
            m_is_syncing_essentials = true;
            auto title = tab.title().isEmpty() ? Optional<String> {} : Optional<String> { ak_string_from_qstring(tab.title()) };
            auto favicon_hash = tab.is_loaded() ? tab.view().favicon_hash() : Optional<String> {};
            tab.set_essential_id(Application::bookmark_store().add_bookmark(tab.url(), AK::move(title), AK::move(favicon_hash), *folder_id));
            m_is_syncing_essentials = false;
        }
    }
    tab.set_pinned_url(tab.url());
}

// An essential that is unpinned leaves its space's essentials, and its bookmark goes with it.
void BrowserWindow::will_unpin_essential(Tab& tab)
{
    if (auto essential_id = tab.essential_id(); essential_id.has_value()) {
        tab.set_essential_id({});
        if (!m_is_syncing_essentials && Application::bookmark_store().find_item_by_id(*essential_id).has_value()) {
            m_is_syncing_essentials = true;
            Application::bookmark_store().remove_item(*essential_id);
            m_is_syncing_essentials = false;
        }
    }
    tab.set_pinned_url({});
}

// A space with no tab of its own shows a welcome page in the background, rather than a new tab in its list. The session
// doesn't keep it, nor does the space, and it goes once another tab is selected.
void BrowserWindow::settle_untouched_new_tabs(Vector<QPointer<Tab>> const& untouched)
{
    Tab* other_tab = nullptr;
    bool has_placeholder = false;
    for (int index = 0; index < m_tabs_container->count(); ++index) {
        auto* tab = m_tabs_container->tab(index);
        if (!tab)
            continue;
        if (tab->is_space_placeholder())
            has_placeholder = true;
        else if (!tab->is_pinned() && !untouched.contains_slow(tab) && !is_untouched_new_tab(*tab) && !other_tab)
            other_tab = tab;
    }
    if (!other_tab && !has_placeholder)
        create_space_placeholder_tab();
    else if (other_tab && m_current_tab && untouched.contains_slow(m_current_tab))
        m_tabs_container->set_current_tab(other_tab);
    for (auto const& tab : untouched) {
        if (!tab || tab == m_current_tab)
            continue;
        if (auto index = tab_index(tab); index >= 0 && m_tabs_container->count() > 1)
            close_tab_without_keeping_it(index);
    }
}

Tab& BrowserWindow::create_space_placeholder_tab()
{
    auto& tab = create_new_tab(Web::HTML::ActivateTab::Yes, TabLocation::end());
    tab.set_space_placeholder(true);
    if (auto session_tab_id = tab.session_tab_id(); session_tab_id.has_value()) {
        session().tab_detached(*session_tab_id);
        tab.clear_session_tab_id();
        sync_session_tab_order();
    }
    tab.navigate(URL::Parser::basic_parse("about:newtab"sv).release_value());
    folder_entries_changed();
    return tab;
}

void BrowserWindow::close_space_placeholder_tab(Tab& tab)
{
    if (!tab.is_space_placeholder() || &tab == m_current_tab)
        return;
    auto index = tab_index(&tab);
    if (index < 0) {
        tab.deleteLater();
        return;
    }
    if (m_tabs_container->count() <= 1)
        return;
    close_tab_without_keeping_it(index);
    folder_entries_changed();
}

// The welcome page that goes somewhere else becomes a tab of the space, which the session keeps from then on.
void BrowserWindow::space_placeholder_url_changed(Tab& tab)
{
    if (!tab.is_space_placeholder() || !tab.is_loaded())
        return;
    if (tab.url().serialize_path().is_empty() || is_untouched_new_tab_url(tab.url()))
        return;
    tab.set_space_placeholder(false);
    if (m_session_window_id.has_value() && !tab.session_tab_id().has_value()) {
        auto insertion_index = tab_index(&tab);
        SessionStore::TabOpened opened {
            .window_id = m_session_window_id,
            .initial_url = URL::URL {},
            .insertion_index = insertion_index >= 0 ? Optional<i64> { insertion_index } : Optional<i64> {},
            .is_active = m_current_tab == &tab ? SessionStore::IsActive::Yes : SessionStore::IsActive::No,
        };
        if (auto session_tab_id = session().tab_opened(AK::move(opened), {}); !session_tab_id.is_error()) {
            tab.set_session_tab_id(session_tab_id.value());
            sync_session_tab_order();
        }
    }
    folder_entries_changed();
}

}
