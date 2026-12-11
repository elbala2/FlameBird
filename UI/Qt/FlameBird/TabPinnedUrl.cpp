/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// FlameBird: The page a pinned tab or an essential was pinned with, which it can go back to.

#include <AK/kmalloc.h>
#include <LibCore/BrowserVersion.h>
#include <LibCore/EventLoop.h>
#include <LibCore/Promise.h>
#include <LibURL/Parser.h>
#include <LibURL/URL.h>
#include <LibWakeLock/DisplaySleepInhibitor.h>
#include <LibWebCommon/HTML/SelectedFile.h>
#include <LibWebView/Application.h>
#include <LibWebView/CaptureAuthorizer.h>
#include <LibWebView/PageTranslation.h>
#include <LibWebView/URL.h>
#include <LibWebView/Utilities.h>
#include <LibWebView/WebContentClient.h>
#include <UI/Qt/Application.h>
#include <UI/Qt/BookmarkPopover.h>
#include <UI/Qt/Bookmarks.h>
#include <UI/Qt/BrowserWindow.h>
#include <UI/Qt/ChromeStyle.h>
#include <UI/Qt/FlameBird/CommandBar.h>
#include <UI/Qt/BookmarkStore.h>
#include <UI/Qt/FlameBird/EssentialsStore.h>
#include <UI/Qt/HubConnection.h>
#include <UI/Qt/Icon.h>
#include <UI/Qt/JavaScriptDialog.h>
#include <UI/Qt/LadybirdButton.h>
#if defined(AK_OS_MACOS)
#    include <UI/Qt/MacWindow.h>
#endif
#include <UI/Qt/Menu.h>
#include <UI/Qt/Motion.h>
#include <UI/Qt/PasskeyPopover.h>
#include <UI/Qt/PermissionPromptPopover.h>
#include <UI/Qt/Popover.h>
#include <UI/Qt/SiteSettingsPopover.h>
#include <UI/Qt/StringUtils.h>
#include <UI/Qt/SuggestionProvider.h>
#include <UI/Qt/SystemAppearance.h>
#include <UI/Qt/Theme.h>
#include <QAction>
#include <QApplication>
#include <QCalendarWidget>
#include <QClipboard>
#include <QColorDialog>
#include <QCursor>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDynamicPropertyChangeEvent>
#include <QFileDialog>
#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMimeDatabase>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QTimeEdit>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace Ladybird {

Optional<URL::URL> Tab::pinned_url() const
{
    if (!m_is_pinned)
        return {};
    if (m_essential_id.has_value()) {
        if (auto item = Application::bookmark_store().find_item_by_id(*m_essential_id); item.has_value() && item->is_bookmark())
            return item->bookmark().url;
    }
    if (auto tab_id = session_tab_id(); tab_id.has_value()) {
        if (auto url = Application::essentials_store().pinned_url(*tab_id); url.has_value())
            return url;
    }
    return m_pinned_url;
}

void Tab::set_pinned_url(Optional<URL::URL> const& url)
{
    m_pinned_url = url;
    // The essential's bookmark follows the page it is pinned with.
    if (m_essential_id.has_value() && url.has_value()) {
        auto& store = Application::bookmark_store();
        if (auto item = store.find_item_by_id(*m_essential_id); item.has_value() && item->is_bookmark() && !item->bookmark().url.equals(*url))
            store.edit_bookmark(*m_essential_id, *url, item->bookmark().title, {});
    }
    auto tab_id = session_tab_id();
    if (!tab_id.has_value())
        return;
    if (url.has_value())
        Application::essentials_store().set_pinned_url(*tab_id, *url);
    else
        Application::essentials_store().forget(*tab_id);
}

bool Tab::is_away_from_pinned_url() const
{
    auto pinned = pinned_url();
    return pinned.has_value() && !pinned->equals(url(), URL::ExcludeFragment::Yes);
}

void Tab::go_back_to_pinned_url()
{
    auto pinned = pinned_url();
    if (!pinned.has_value() || !is_loaded())
        return;
    navigate(*pinned);
}

}
