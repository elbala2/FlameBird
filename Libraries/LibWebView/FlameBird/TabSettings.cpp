/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <LibWebView/FlameBird/TabSettings.h>

namespace WebView::FlameBird {

static constexpr auto AUTOHIDE_SIDEBAR_KEY = "autohideSidebar"sv;
static constexpr auto AUTOHIDE_TOOLBAR_KEY = "autohideToolbar"sv;
static constexpr auto SHOW_ESSENTIALS_AS_ICONS_KEY = "showEssentialsAsIcons"sv;
static constexpr auto SHOW_SIDEBAR_FOLDERS_KEY = "showSidebarFolders"sv;
static constexpr auto SHOW_SPACE_SWITCHER_KEY = "showSpaceSwitcher"sv;
static constexpr auto SHOW_SIDEBAR_NEW_TAB_BUTTON_KEY = "showSidebarNewTabButton"sv;
static constexpr auto SIDEBAR_TOP_BUTTONS_KEY = "sidebarTopButtons"sv;
static constexpr auto SIDEBAR_BUTTONS_KEY = "sidebarFooterButtons"sv;
static constexpr auto ESSENTIALS_MAX_COLUMNS_KEY = "essentialsMaxColumns"sv;
static constexpr auto ESSENTIALS_FILL_WIDTH_KEY = "essentialsFillWidth"sv;
static constexpr auto ESSENTIALS_CENTERED_KEY = "essentialsCentered"sv;
static constexpr auto ESSENTIALS_TILE_HEIGHT_KEY = "essentialsTileHeight"sv;
static constexpr auto COMMAND_BAR_SEARCH_ENGINES_KEY = "commandBarSearchEngines"sv;

void serialize_tab_settings(JsonObject& json, TabSettings const& settings)
{
    json.set(AUTOHIDE_SIDEBAR_KEY, settings.autohide_sidebar);
    json.set(AUTOHIDE_TOOLBAR_KEY, settings.autohide_toolbar);
    json.set(SHOW_ESSENTIALS_AS_ICONS_KEY, settings.show_essentials_as_icons);
    json.set(SHOW_SIDEBAR_FOLDERS_KEY, settings.show_sidebar_folders);
    json.set(SHOW_SPACE_SWITCHER_KEY, settings.show_space_switcher);
    json.set(SHOW_SIDEBAR_NEW_TAB_BUTTON_KEY, settings.show_sidebar_new_tab_button);
    json.set(SIDEBAR_TOP_BUTTONS_KEY, settings.sidebar_top_buttons);
    json.set(SIDEBAR_BUTTONS_KEY, settings.sidebar_buttons);
    json.set(ESSENTIALS_MAX_COLUMNS_KEY, settings.essentials_max_columns);
    json.set(ESSENTIALS_FILL_WIDTH_KEY, settings.essentials_fill_width);
    json.set(ESSENTIALS_CENTERED_KEY, settings.essentials_centered);
    json.set(ESSENTIALS_TILE_HEIGHT_KEY, settings.essentials_tile_height);
    json.set(COMMAND_BAR_SEARCH_ENGINES_KEY, settings.command_bar_search_engines);
}

void parse_tab_settings(JsonObject const& json, TabSettings& settings)
{
    if (auto autohide_sidebar = json.get_bool(AUTOHIDE_SIDEBAR_KEY); autohide_sidebar.has_value())
        settings.autohide_sidebar = *autohide_sidebar;
    if (auto autohide_toolbar = json.get_bool(AUTOHIDE_TOOLBAR_KEY); autohide_toolbar.has_value())
        settings.autohide_toolbar = *autohide_toolbar;
    if (auto value = json.get_bool(SHOW_ESSENTIALS_AS_ICONS_KEY); value.has_value())
        settings.show_essentials_as_icons = *value;
    if (auto value = json.get_bool(SHOW_SIDEBAR_FOLDERS_KEY); value.has_value())
        settings.show_sidebar_folders = *value;
    if (auto value = json.get_bool(SHOW_SPACE_SWITCHER_KEY); value.has_value())
        settings.show_space_switcher = *value;
    if (auto value = json.get_bool(SHOW_SIDEBAR_NEW_TAB_BUTTON_KEY); value.has_value())
        settings.show_sidebar_new_tab_button = *value;
    if (auto value = json.get_string(SIDEBAR_TOP_BUTTONS_KEY); value.has_value())
        settings.sidebar_top_buttons = *value;
    if (auto value = json.get_string(SIDEBAR_BUTTONS_KEY); value.has_value())
        settings.sidebar_buttons = *value;
    if (auto value = json.get_integer<u8>(ESSENTIALS_MAX_COLUMNS_KEY); value.has_value() && *value >= 1 && *value <= 6)
        settings.essentials_max_columns = *value;
    if (auto value = json.get_bool(ESSENTIALS_FILL_WIDTH_KEY); value.has_value())
        settings.essentials_fill_width = *value;
    if (auto value = json.get_bool(ESSENTIALS_CENTERED_KEY); value.has_value())
        settings.essentials_centered = *value;
    if (auto value = json.get_integer<u8>(ESSENTIALS_TILE_HEIGHT_KEY); value.has_value() && *value >= 24 && *value <= 72)
        settings.essentials_tile_height = *value;
    if (auto value = json.get_string(COMMAND_BAR_SEARCH_ENGINES_KEY); value.has_value())
        settings.command_bar_search_engines = *value;
}

}
