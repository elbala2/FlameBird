/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// FlameBird: What the application tells every window about the spaces and the media that plays.

#include <AK/Hex.h>
#include <AK/HashTable.h>
#include <AK/NumericLimits.h>
#include <LibCore/ArgsParser.h>
#include <LibCore/BrowserVersion.h>
#include <LibCore/Environment.h>
#include <LibCore/EventLoop.h>
#include <LibCore/FileWatcher.h>
#include <LibCore/GeolocationProvider.h>
#include <LibCore/Process.h>
#include <LibCore/Socket.h>
#include <LibCore/System.h>
#include <LibDatabase/Database.h>
#include <LibHTTP/HeaderList.h>
#include <LibIPC/Encoder.h>
#include <LibIPC/Transport.h>
#include <LibURL/InternalURLs.h>
#include <LibURL/Parser.h>
#include <LibURL/URL.h>
#include <LibWebCommon/MimeSniff/MimeType.h>
#include <LibWebCommon/WebView/Utilities.h>
#include <LibWebView/AutocompleteService.h>
#include <LibWebView/BrowserProcess.h>
#include <LibWebView/CanonicalTraversable.h>
#include <LibWebView/CrashReport.h>
#include <LibWebView/CrashReportOutbox.h>
#include <LibWebView/CrashReportStore.h>
#include <LibWebView/FaviconStore.h>
#include <LibWebView/HistoryStore.h>
#include <LibWebView/NotificationBackend.h>
#include <LibWebView/PageTranslation.h>
#include <LibWebView/PictureInPictureManager.h>
#include <LibWebView/ReportSubmission.h>
#include <UI/Qt/BackgroundTabLoader.h>
#include <UI/Qt/BookmarkStore.h>
#include <UI/Qt/BookmarksPage.h>
#include <UI/Qt/FlameBird/EssentialsStore.h>
#include <UI/Qt/FlameBird/SpaceStore.h>
#include <UI/Qt/SystemAppearance.h>
#if defined(AK_OS_MACOS)
#    include <AK/AtomicRefCounted.h>
#    include <LibCore/MachPort.h>
#    include <LibIPC/MachBootstrapListener.h>
#    include <LibIPC/Transport.h>
#    include <LibIPC/TransportBootstrapMach.h>
#    include <LibWebView/MediaSessionPlatformBackendMacOS.h>
#    include <LibWebView/NotificationBackendMacOS.h>
#    include <mach/mach.h>
#elif defined(AK_OS_LINUX) || defined(AK_OS_FREEBSD)
#    include <LibWebView/NotificationBackendFreedesktop.h>
#endif
#include <LibWebView/NoOpNotificationBackend.h>
#include <LibWebView/SystemDescription.h>
#include <LibWebView/Translator.h>
#include <LibWebView/URL.h>
#include <LibWebView/Utilities.h>
#include <LibWebView/WebCompatReport.h>
#include <LibWebView/WebContentPage.h>
#include <UI/Qt/Application.h>
#include <UI/Qt/BookmarkDialog.h>
#include <UI/Qt/Bookmarks.h>
#include <UI/Qt/ChromeLayout.h>
#include <UI/Qt/CompositorLayersWindow.h>
#include <UI/Qt/DownloadsPage.h>
#include <UI/Qt/EventLoopImplementationQt.h>
#include <UI/Qt/ExternalURLHandler.h>
#include <UI/Qt/HistoryPage.h>
#include <UI/Qt/Menu.h>
#include <UI/Qt/PageCard.h>
#include <UI/Qt/PictureInPictureWindow.h>
#include <UI/Qt/PlainText.h>
#include <UI/Qt/Popover.h>
#include <UI/Qt/ProcessManagerWindow.h>
#include <UI/Qt/RemoteDownloads.h>
#include <UI/Qt/SessionStore.h>
#include <UI/Qt/StringUtils.h>
#include <UI/Qt/Tab.h>
#include <UI/Qt/Theme.h>
#include <UI/Qt/VersionPage.h>
#include <UI/Qt/WebContentView.h>
#include <UI/Qt/WebUIPage.h>
#if defined(AK_OS_MACOS)
#    include <UI/Qt/ApplicationIcon.h>
#    include <UI/Qt/CaptureAuthorizerMacOS.h>
#    include <UI/Qt/DefaultBrowserMacOS.h>
#    include <UI/Qt/LaunchURLsMacOS.h>
#    include <UI/Qt/MacWindow.h>
#    include <UI/Qt/ScrollbarPreferencesMac.h>
#    include <UI/Qt/SpellCheckerMac.h>
#endif
#if defined(LADYBIRD_HAS_SPARKLE)
#    include <UI/Qt/SoftwareUpdaterMac.h>
#endif
#if defined(LADYBIRD_HAS_TRANSLATOR)
#    include <UI/Qt/TranslatorMac.h>
#endif
#if defined(AK_OS_LINUX)
#    include <UI/Qt/DefaultBrowserLinux.h>
#    include <UI/Qt/X11Window.h>
#endif
#if defined(AK_OS_WINDOWS)
#    include <UI/Qt/DefaultBrowserWindows.h>
#endif
#if !defined(AK_OS_WINDOWS)
#    include <sys/wait.h>
#    include <unistd.h>
#endif
#include <QAction>
#include <QActionGroup>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileOpenEvent>
#include <QFont>
#include <QKeySequence>
#include <QLocale>
#include <QLoggingCategory>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QMimeDatabase>
#include <QPointer>
#include <QSaveFile>
#include <QScreen>
#include <QShortcut>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QTimer>
#if defined(AK_OS_MACOS)
#    include <QUtiMimeConverter>
#endif
#if defined(AK_OS_MACOS) || defined(AK_OS_WINDOWS)
#    include <LibCore/TimeZoneWatcher.h>
#endif
#if defined(AK_OS_WINDOWS)
#    include <AK/TemporaryChange.h>
#    include <AK/Windows.h>
#    include <QAbstractNativeEventFilter>
#endif

namespace Ladybird {

void Application::set_media_session_state(Optional<Web::MediaSession::MediaSessionState> state)
{
    m_media_session_state = move(state);
    for (auto* widget : QApplication::topLevelWidgets()) {
        if (auto* window = qobject_cast<BrowserWindow*>(widget))
            window->update_media_center();
    }
}

void Application::ensure_space_bookmark_folders()
{
    auto& spaces = space_store();
    auto& bookmarks = bookmark_store();

    auto is_folder = [&](Optional<String> const& id) {
        if (!id.has_value())
            return false;
        auto item = bookmarks.find_item_by_id(*id);
        return item.has_value() && item->is_folder();
    };

    // A space whose folder was deleted gets a new one. Its bookmarks, if the folder went, are gone with it, but the
    // space keeps its own set rather than falling back to another space's.
    bool migrate_first_space = false;
    for (size_t index = 0; index < spaces.spaces().size(); ++index) {
        auto const& space = spaces.spaces()[index];
        if (is_folder(space.folder_id))
            continue;

        // The first space used to keep its bookmarks at the top level, which is what is moved into its new folder below.
        if (index == 0 && !space.folder_id.has_value())
            migrate_first_space = true;

        auto folder_id = bookmarks.add_folder(space.name);
        spaces.set_folder_id(space.id, folder_id);
    }

    // The top-level bookmarks belonged to the first space before each space had a folder. They move into its folder,
    // while the other spaces' folders and the essentials' folders stay where they are.
    if (migrate_first_space) {
        auto const& first_space = spaces.spaces().first();
        if (is_folder(first_space.folder_id)) {
            HashTable<String> folders_that_stay;
            for (auto const& id : spaces.space_folder_ids())
                folders_that_stay.set(id);

            Vector<String> bookmarks_to_move;
            for (auto const& item : bookmarks.root_items()) {
                if (!folders_that_stay.contains(item.id))
                    bookmarks_to_move.append(item.id);
            }
            for (auto const& id : bookmarks_to_move)
                bookmarks.move_item(id, *first_space.folder_id, NumericLimits<size_t>::max());
        }
    }

    // An essentials folder sits inside its space's folder, as the other spaces' already do.
    for (auto const& space : spaces.spaces()) {
        if (!is_folder(space.folder_id) || !is_folder(space.essentials_folder_id))
            continue;

        auto folder = bookmarks.find_item_by_id(*space.folder_id);
        bool essentials_are_inside = false;
        for (auto const& child : folder->folder().children) {
            if (child.id == *space.essentials_folder_id) {
                essentials_are_inside = true;
                break;
            }
        }
        if (!essentials_are_inside)
            bookmarks.move_item(*space.essentials_folder_id, *space.folder_id, NumericLimits<size_t>::max());
    }
}

Optional<String> Application::current_space_bookmark_folder_id() const
{
    // Without a window, as when a menu is used from the application itself, the space last shown is the current one.
    auto* window = active_window_if_any();
    auto space_id = window ? window->current_space_id() : space_store().current_space_id();
    auto space = space_store().find(space_id);
    if (!space.has_value())
        return {};
    return space->folder_id;
}

void Application::spaces_changed()
{
    for (auto* widget : QApplication::topLevelWidgets()) {
        if (auto* window = as_if<BrowserWindow>(widget))
            window->spaces_changed();
    }
}

}
