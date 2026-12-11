/*
 * Copyright (c) 2026, the FlameBird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/ByteString.h>
#include <AK/HashMap.h>
#include <AK/Optional.h>
#include <AK/kmalloc.h>
#include <LibURL/URL.h>
#include <UI/Qt/SessionStore.h>

namespace Ladybird {

// FlameBird: the page each pinned tab, or essential, was pinned with. The tab can wander off to other pages, and goes
// back to this one when asked to, or when it is "closed". Kept by the tab's session row, so it survives restarts.
class EssentialsStore {
public:
    AK_ALLOC_WITH_KMALLOC;

    static EssentialsStore create(ByteString path);

    Optional<URL::URL> pinned_url(SessionTabId) const;
    void set_pinned_url(SessionTabId, URL::URL const&);
    void forget(SessionTabId);

private:
    explicit EssentialsStore(ByteString path);

    void persist() const;

    ByteString m_path;
    HashMap<SessionTabId, URL::URL> m_pinned_urls;
};

}
