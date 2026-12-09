/*
 * Copyright (c) 2026-present, the FlameBird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/Array.h>
#include <AK/String.h>
#include <AK/StringView.h>
#include <AK/Vector.h>
#include <UI/Qt/Icon.h>

namespace Ladybird {

// FlameBird: the buttons that can sit at the foot of the sidebar. Which ones do, and in what order, is kept in the tab
// settings as their ids separated by commas, and chosen by dragging in Customize Sidebar.
struct SidebarButtonKind {
    StringView id;
    StringView label;
    ChromeIcon icon;
};

inline constexpr Array sidebar_button_kinds {
    SidebarButtonKind { "downloads"sv, "Downloads"sv, ChromeIcon::Download },
    SidebarButtonKind { "new-tab"sv, "New tab"sv, ChromeIcon::NewTab },
    SidebarButtonKind { "bookmarks"sv, "Bookmarks"sv, ChromeIcon::Bookmarks },
    SidebarButtonKind { "history"sv, "History"sv, ChromeIcon::Document },
    SidebarButtonKind { "all-tabs"sv, "All tabs"sv, ChromeIcon::AllTabs },
    SidebarButtonKind { "search-tabs"sv, "Search tabs"sv, ChromeIcon::Search },
    SidebarButtonKind { "reopen-tab"sv, "Reopen closed tab"sv, ChromeIcon::Reload },
    SidebarButtonKind { "new-window"sv, "New window"sv, ChromeIcon::Globe },
    SidebarButtonKind { "private-window"sv, "New private window"sv, ChromeIcon::Person },
    SidebarButtonKind { "settings"sv, "Settings"sv, ChromeIcon::SiteSettings },
    SidebarButtonKind { "customize"sv, "Customize sidebar"sv, ChromeIcon::Sidebar },
};

inline SidebarButtonKind const* find_sidebar_button_kind(StringView id)
{
    for (auto const& kind : sidebar_button_kinds) {
        if (kind.id == id)
            return &kind;
    }
    return nullptr;
}

// The known ids in the setting, in order and each once.
inline Vector<String> parse_sidebar_buttons(StringView setting)
{
    Vector<String> ids;
    for (auto part : setting.split_view(',')) {
        auto id = part.trim_whitespace();
        if (!find_sidebar_button_kind(id))
            continue;
        auto string = MUST(String::from_utf8(id));
        if (!ids.contains_slow(string))
            ids.append(move(string));
    }
    return ids;
}

inline String serialize_sidebar_buttons(Vector<String> const& ids)
{
    return MUST(String::join(',', ids));
}

}
