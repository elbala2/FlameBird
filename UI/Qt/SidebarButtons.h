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

// FlameBird: the buttons that can sit in the sidebar's top row and at its foot. Which ones do, and in what order, is
// kept in the tab settings as their ids separated by commas, and chosen by dragging in Customize Sidebar.
enum class SidebarButtonRow : u8 {
    Top,
    Foot,
};

struct SidebarButtonKind {
    StringView id;
    StringView label;
    ChromeIcon icon;
    // The navigation buttons are the top row's own, as they move with the address field.
    bool top_row_only { false };
    // A flexible space takes the room left in its row, and a row can have any number of them.
    bool is_spacer { false };
};

inline constexpr StringView SIDEBAR_SPACER_ID = "spacer"sv;
inline constexpr StringView SIDEBAR_MENU_ID = "menu"sv;
inline constexpr StringView SIDEBAR_NAVIGATION_ID = "navigation"sv;
// The window's minimize, maximize and close buttons. While they are in neither row, they stay at the window's edge.
inline constexpr StringView SIDEBAR_WINDOW_CONTROLS_ID = "window-controls"sv;
// The current space's icon and name, with a menu of the spaces.
inline constexpr StringView SIDEBAR_SPACE_SELECTOR_ID = "space-selector"sv;

inline constexpr Array sidebar_button_kinds {
    SidebarButtonKind { "spacer"sv, "Flexible space"sv, ChromeIcon::DoubleChevronRight, false, true },
    SidebarButtonKind { "menu"sv, "Menu"sv, ChromeIcon::Hub, false, false },
    SidebarButtonKind { "window-controls"sv, "Window buttons"sv, ChromeIcon::WindowClose, false, false },
    SidebarButtonKind { "space-selector"sv, "Space selector"sv, ChromeIcon::Folder, false, false },
    SidebarButtonKind { "navigation"sv, "Back, forward, reload"sv, ChromeIcon::Back, true, false },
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

inline bool sidebar_button_fits_row(StringView id, SidebarButtonRow row)
{
    auto const* kind = find_sidebar_button_kind(id);
    return kind && (row == SidebarButtonRow::Top || !kind->top_row_only);
}

// The known ids in the setting that belong in the row, in order. Each button shows once; spaces as often as they are
// given.
inline Vector<String> parse_sidebar_buttons(StringView setting, SidebarButtonRow row)
{
    Vector<String> ids;
    for (auto part : setting.split_view(',')) {
        auto id = part.trim_whitespace();
        if (!sidebar_button_fits_row(id, row))
            continue;
        auto string = MUST(String::from_utf8(id));
        if (id != SIDEBAR_SPACER_ID && ids.contains_slow(string))
            continue;
        ids.append(move(string));
    }
    return ids;
}

struct SidebarButtonRows {
    Vector<String> top;
    Vector<String> foot;
};

// Both rows, with a button that is in both kept only in the top row.
inline SidebarButtonRows parse_sidebar_button_rows(StringView top_setting, StringView foot_setting)
{
    SidebarButtonRows rows { parse_sidebar_buttons(top_setting, SidebarButtonRow::Top), parse_sidebar_buttons(foot_setting, SidebarButtonRow::Foot) };
    rows.foot.remove_all_matching([&](auto const& id) { return id != SIDEBAR_SPACER_ID && rows.top.contains_slow(id); });
    return rows;
}

inline String serialize_sidebar_buttons(Vector<String> const& ids)
{
    return MUST(String::join(',', ids));
}

}
