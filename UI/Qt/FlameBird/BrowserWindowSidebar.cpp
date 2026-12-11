/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// FlameBird: The sidebar's buttons and menu, the command bar and the media center.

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

void BrowserWindow::trigger_sidebar_button(StringView id)
{
    auto& application = Application::the();
    if (id == "new-tab"sv)
        open_new_tab();
    else if (id == "bookmarks"sv)
        application.activate_or_open_tab_with_url(URL::about_bookmarks());
    else if (id == "history"sv)
        application.activate_or_open_tab_with_url(URL::about_history());
    else if (id == "all-tabs"sv)
        show_all_tabs();
    else if (id == "search-tabs"sv)
        application.search_tabs_action()->trigger();
    else if (id == "reopen-tab"sv)
        m_reopen_closed_tab_action->trigger();
    else if (id == "new-window"sv)
        application.new_window_action()->trigger();
    else if (id == "private-window"sv)
        application.new_private_window_action()->trigger();
    else if (id == "settings"sv)
        application.open_settings_action()->trigger();
    else if (id == "customize"sv)
        show_customize_sidebar();
}

void BrowserWindow::show_customize_sidebar()
{
    if (!m_customize_sidebar)
        m_customize_sidebar = new CustomizeSidebar(*this);
    m_customize_sidebar->open();
}

bool BrowserWindow::show_command_bar(Tab& tab, bool opens_new_tab)
{
    if (m_is_popup_window == IsPopupWindow::Yes || tab_index(&tab) < 0 || !tab.is_loaded())
        return false;
    if (!m_command_bar)
        m_command_bar = new CommandBar(*this, *m_tabs_container);
    m_command_bar->open(tab, opens_new_tab ? CommandBar::OpensNewTab::Yes : CommandBar::OpensNewTab::No);
    return true;
}

void BrowserWindow::show_sidebar_context_menu(QPoint global_position)
{
    auto& store = Application::space_store();
    auto current_space = current_space_id();

    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction("New Tab", this, [this] { open_new_tab(); });
    menu->addAction("New Folder…", this, [this] {
        bool accepted = false;
        auto title = QInputDialog::getText(this, "New folder", "Folder name:", QLineEdit::Normal, {}, &accepted).trimmed();
        if (!accepted || title.isEmpty())
            return;
        auto const& root_folder_id = m_tabs_container->tab_bar()->sidebar_folders().root_folder_id();
        Application::bookmark_store().add_folder(ak_string_from_qstring(title), root_folder_id.has_value() ? Optional<String const&> { *root_folder_id } : Optional<String const&> {});
    });
    menu->addSeparator();

    if (is_private() == WebView::IsPrivate::No) {
        auto* spaces_menu = menu->addMenu("Spaces");
        auto text = Theme::chrome_palette(*this).color(QPalette::ButtonText);
        for (auto const& space : store.spaces()) {
            auto* action = spaces_menu->addAction(space_icon(space, text, 16, devicePixelRatioF()), qstring_from_ak_string(space.name), this, [this, id = space.id] { switch_to_space(id); });
            action->setCheckable(true);
            action->setChecked(space.id == current_space);
        }
        menu->addAction("New Space…", this, [this] { create_space(); });
        menu->addAction("Rename Space…", this, [this, current_space] { rename_space(current_space); });
        menu->addAction("Theme Colors…", this, [this, current_space] { choose_space_colors(current_space); });
        auto* delete_action = menu->addAction("Delete Space…", this, [this, current_space] { delete_space(current_space); });
        delete_action->setEnabled(store.spaces().size() > 1);
        menu->addSeparator();
    }

    menu->addAction("Customize Sidebar…", this, [this] { show_customize_sidebar(); });
    menu->addSeparator();
    menu->addActions(m_window_context_menu->actions());

    menu->popup(global_position);
}

void BrowserWindow::update_media_center()
{
    m_tabs_container->update_media_center();
}

}
