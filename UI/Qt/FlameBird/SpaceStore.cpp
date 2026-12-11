/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/JsonArray.h>
#include <AK/JsonObject.h>
#include <AK/Random.h>
#include <LibFileSystem/FileSystem.h>
#include <LibURL/Parser.h>
#include <LibWebView/Utilities.h>
#include <UI/Qt/FlameBird/SpaceStore.h>

namespace Ladybird {

static constexpr auto VERSION_KEY = "version"sv;
static constexpr auto CURRENT_KEY = "current"sv;
static constexpr auto SPACES_KEY = "spaces"sv;
static constexpr auto ID_KEY = "id"sv;
static constexpr auto NAME_KEY = "name"sv;
static constexpr auto ICON_KEY = "icon"sv;
static constexpr auto COLORS_KEY = "colors"sv;
static constexpr auto FOLDER_KEY = "folder"sv;
static constexpr auto TABS_KEY = "tabs"sv;
static constexpr auto ESSENTIALS_KEY = "essentials"sv;
static constexpr auto URL_KEY = "url"sv;
static constexpr auto TITLE_KEY = "title"sv;
static constexpr auto PINNED_KEY = "pinned"sv;
static constexpr auto PINNED_URL_KEY = "pinnedUrl"sv;

static constexpr auto DEFAULT_SPACE_ID = "default"sv;

static Optional<URL::URL> parse_url(Optional<String const&> string)
{
    if (!string.has_value())
        return {};
    return URL::Parser::basic_parse(string->bytes_as_string_view());
}

SpaceStore::SpaceStore(ByteString path)
    : m_path(move(path))
{
}

SpaceStore SpaceStore::create(ByteString path)
{
    SpaceStore store { move(path) };

    if (!store.m_path.is_empty() && FileSystem::exists(store.m_path)) {
        auto json = WebView::read_json_file(store.m_path);
        if (json.is_error()) {
            warnln("Unable to read the FlameBird spaces: {}", json.error());
        } else {
            auto const& root = json.value();
            if (auto current = root.get_string(CURRENT_KEY); current.has_value())
                store.m_current_space_id = String { *current };

            if (auto spaces = root.get_array(SPACES_KEY); spaces.has_value()) {
                spaces->for_each([&](JsonValue const& value) {
                    if (!value.is_object())
                        return;
                    auto const& object = value.as_object();
                    auto id = object.get_string(ID_KEY);
                    if (!id.has_value() || store.find(*id).has_value())
                        return;

                    Space space {
                        .id = String { *id },
                        .name = object.get_string(NAME_KEY).copy().value_or("Space"_string),
                        .icon = object.get_string(ICON_KEY).copy().value_or({}),
                        .folder_id = object.get_string(FOLDER_KEY).copy(),
                        .essentials_folder_id = object.get_string(ESSENTIALS_KEY).copy(),
                        .tabs = {},
                    };
                    if (auto colors = object.get_array(COLORS_KEY); colors.has_value()) {
                        colors->for_each([&](JsonValue const& color) {
                            if (color.is_string() && space.colors.size() < 3)
                                space.colors.append(color.as_string());
                        });
                    }

                    if (auto tabs = object.get_array(TABS_KEY); tabs.has_value()) {
                        tabs->for_each([&](JsonValue const& tab_value) {
                            if (!tab_value.is_object())
                                return;
                            auto const& tab = tab_value.as_object();
                            auto url = parse_url(tab.get_string(URL_KEY));
                            if (!url.has_value())
                                return;
                            space.tabs.append({
                                .url = url.release_value(),
                                .title = tab.get_string(TITLE_KEY).copy(),
                                .pinned = tab.get_bool(PINNED_KEY).value_or(false),
                                .pinned_url = parse_url(tab.get_string(PINNED_URL_KEY)),
                            });
                        });
                    }
                    store.m_spaces.append(move(space));
                });
            }
        }
    }

    store.ensure_default_space();
    return store;
}

void SpaceStore::ensure_default_space()
{
    if (m_spaces.is_empty()) {
        m_spaces.append({
            .id = MUST(String::from_utf8(DEFAULT_SPACE_ID)),
            .name = "Home"_string,
            .icon = {},
            .folder_id = {},
            .essentials_folder_id = {},
            .tabs = {},
        });
    }
    if (!find(m_current_space_id).has_value())
        m_current_space_id = m_spaces.first().id;
}

Optional<Space const&> SpaceStore::find(StringView id) const
{
    for (auto const& space : m_spaces) {
        if (space.id == id)
            return space;
    }
    return {};
}

Optional<size_t> SpaceStore::index_of(StringView id) const
{
    for (size_t index = 0; index < m_spaces.size(); ++index) {
        if (m_spaces[index].id == id)
            return index;
    }
    return {};
}

void SpaceStore::set_current_space_id(String const& id)
{
    if (m_current_space_id == id || !find(id).has_value())
        return;
    m_current_space_id = id;
    persist();
}

String SpaceStore::add_space(String name, String icon, Optional<String> folder_id)
{
    auto id = generate_random_uuid();
    m_spaces.append({
        .id = id,
        .name = move(name),
        .icon = move(icon),
        .folder_id = move(folder_id),
        .essentials_folder_id = {},
        .tabs = {},
    });
    persist();
    return id;
}

void SpaceStore::rename_space(StringView id, String name, String icon)
{
    auto index = index_of(id);
    if (!index.has_value())
        return;
    m_spaces[*index].name = move(name);
    m_spaces[*index].icon = move(icon);
    persist();
}

void SpaceStore::remove_space(StringView id)
{
    auto index = index_of(id);
    if (!index.has_value() || m_spaces.size() <= 1)
        return;
    m_spaces.remove(*index);
    ensure_default_space();
    persist();
}

void SpaceStore::set_saved_tabs(StringView id, Vector<SavedSpaceTab> tabs)
{
    auto index = index_of(id);
    if (!index.has_value())
        return;
    m_spaces[*index].tabs = move(tabs);
    persist();
}

void SpaceStore::set_folder_id(StringView id, String folder_id)
{
    auto index = index_of(id);
    if (!index.has_value())
        return;
    m_spaces[*index].folder_id = move(folder_id);
    persist();
}

void SpaceStore::set_essentials_folder_id(StringView id, String folder_id)
{
    auto index = index_of(id);
    if (!index.has_value())
        return;
    m_spaces[*index].essentials_folder_id = move(folder_id);
    persist();
}

void SpaceStore::set_colors(StringView id, Vector<String> colors)
{
    auto index = index_of(id);
    if (!index.has_value())
        return;
    m_spaces[*index].colors = move(colors);
    persist();
}

Vector<String> SpaceStore::space_folder_ids() const
{
    Vector<String> ids;
    for (auto const& space : m_spaces) {
        if (space.folder_id.has_value())
            ids.append(*space.folder_id);
        if (space.essentials_folder_id.has_value())
            ids.append(*space.essentials_folder_id);
    }
    return ids;
}

void SpaceStore::persist() const
{
    if (m_path.is_empty())
        return;

    JsonArray spaces;
    for (auto const& space : m_spaces) {
        JsonArray tabs;
        for (auto const& tab : space.tabs) {
            JsonObject tab_object;
            tab_object.set(URL_KEY, tab.url.serialize());
            if (tab.title.has_value())
                tab_object.set(TITLE_KEY, *tab.title);
            tab_object.set(PINNED_KEY, tab.pinned);
            if (tab.pinned_url.has_value())
                tab_object.set(PINNED_URL_KEY, tab.pinned_url->serialize());
            tabs.must_append(move(tab_object));
        }

        JsonObject object;
        object.set(ID_KEY, space.id);
        object.set(NAME_KEY, space.name);
        object.set(ICON_KEY, space.icon);
        if (space.folder_id.has_value())
            object.set(FOLDER_KEY, *space.folder_id);
        if (space.essentials_folder_id.has_value())
            object.set(ESSENTIALS_KEY, *space.essentials_folder_id);
        object.set(TABS_KEY, move(tabs));
        if (!space.colors.is_empty()) {
            JsonArray colors;
            for (auto const& color : space.colors)
                colors.must_append(color);
            object.set(COLORS_KEY, move(colors));
        }
        spaces.must_append(move(object));
    }

    JsonObject root;
    root.set(VERSION_KEY, 1);
    root.set(CURRENT_KEY, m_current_space_id);
    root.set(SPACES_KEY, move(spaces));
    if (auto result = WebView::write_json_file(m_path, root); result.is_error())
        warnln("Unable to persist the FlameBird spaces: {}", result.error());
}

}
