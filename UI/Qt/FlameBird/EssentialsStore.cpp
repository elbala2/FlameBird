/*
 * Copyright (c) 2026, the FlameBird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/JsonObject.h>
#include <LibFileSystem/FileSystem.h>
#include <LibURL/Parser.h>
#include <LibWebView/Utilities.h>
#include <UI/Qt/FlameBird/EssentialsStore.h>

namespace Ladybird {

static constexpr auto VERSION_KEY = "version"sv;
static constexpr auto PINNED_URLS_KEY = "pinnedUrls"sv;

EssentialsStore::EssentialsStore(ByteString path)
    : m_path(move(path))
{
}

EssentialsStore EssentialsStore::create(ByteString path)
{
    EssentialsStore store { move(path) };
    if (store.m_path.is_empty() || !FileSystem::exists(store.m_path))
        return store;

    auto json = WebView::read_json_file(store.m_path);
    if (json.is_error()) {
        warnln("Unable to read the FlameBird essentials: {}", json.error());
        return store;
    }

    if (auto pinned_urls = json.value().get_object(PINNED_URLS_KEY); pinned_urls.has_value()) {
        pinned_urls->for_each_member([&](String const& key, JsonValue const& value) {
            auto tab_id = key.to_number<SessionTabId>();
            if (!tab_id.has_value() || !value.is_string())
                return;
            if (auto url = URL::Parser::basic_parse(value.as_string().bytes_as_string_view()); url.has_value())
                store.m_pinned_urls.set(*tab_id, url.release_value());
        });
    }
    return store;
}

Optional<URL::URL> EssentialsStore::pinned_url(SessionTabId tab_id) const
{
    if (auto url = m_pinned_urls.get(tab_id); url.has_value())
        return *url;
    return {};
}

void EssentialsStore::set_pinned_url(SessionTabId tab_id, URL::URL const& url)
{
    if (auto existing = m_pinned_urls.get(tab_id); existing.has_value() && existing->equals(url))
        return;
    m_pinned_urls.set(tab_id, url);
    persist();
}

void EssentialsStore::forget(SessionTabId tab_id)
{
    if (m_pinned_urls.remove(tab_id))
        persist();
}

void EssentialsStore::persist() const
{
    if (m_path.is_empty())
        return;

    JsonObject pinned_urls;
    for (auto const& [tab_id, url] : m_pinned_urls) {
        auto key = String::number(tab_id);
        pinned_urls.set(key, url.serialize());
    }

    JsonObject root;
    root.set(VERSION_KEY, 1);
    root.set(PINNED_URLS_KEY, move(pinned_urls));
    if (auto result = WebView::write_json_file(m_path, root); result.is_error())
        warnln("Unable to persist the FlameBird essentials: {}", result.error());
}

}
