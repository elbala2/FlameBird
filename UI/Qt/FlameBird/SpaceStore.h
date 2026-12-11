/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/ByteString.h>
#include <AK/Optional.h>
#include <AK/String.h>
#include <AK/Vector.h>
#include <AK/kmalloc.h>
#include <LibURL/URL.h>

namespace Ladybird {

// FlameBird: a space is a set of tabs and essentials of its own, with its own bookmark folder in the sidebar. A window
// shows one space at a time; the others' tabs wait out of sight, and are kept here so that they survive restarts.
struct SavedSpaceTab {
    URL::URL url;
    Optional<String> title;
    bool pinned { false };
    Optional<URL::URL> pinned_url;
};

struct Space {
    String id;
    String name;
    // An emoji or letter, drawn on the space's button.
    String icon;
    // The bookmark folder the sidebar shows as the space's own. Every space, the first included, has one.
    Optional<String> folder_id;
    // The bookmark folder that holds the space's essentials, one bookmark each.
    Optional<String> essentials_folder_id;
    Vector<SavedSpaceTab> tabs;
    // The space's theme: up to three colors, each "#RRGGBBAA", that tint the sidebar and the toolbar as a gradient.
    // With none, the space takes the browser's own colors.
    Vector<String> colors {};
};

class SpaceStore {
public:
    AK_ALLOC_WITH_KMALLOC;

    static SpaceStore create(ByteString path);
    // FlameBird keeps its other files of the profile beside this one.
    ByteString const& path() const { return m_path; }

    Vector<Space> const& spaces() const { return m_spaces; }
    Optional<Space const&> find(StringView id) const;
    Optional<size_t> index_of(StringView id) const;

    String const& current_space_id() const { return m_current_space_id; }
    void set_current_space_id(String const&);

    String add_space(String name, String icon, Optional<String> folder_id);
    void rename_space(StringView id, String name, String icon);
    void remove_space(StringView id);
    void set_saved_tabs(StringView id, Vector<SavedSpaceTab>);
    void set_folder_id(StringView id, String folder_id);
    void set_essentials_folder_id(StringView id, String folder_id);
    void set_colors(StringView id, Vector<String> colors);

    // The ids of the bookmark folders that belong to spaces, which no space's sidebar shows.
    Vector<String> space_folder_ids() const;

private:
    explicit SpaceStore(ByteString path);

    void ensure_default_space();
    void persist() const;

    ByteString m_path;
    Vector<Space> m_spaces;
    String m_current_space_id;
};

}
