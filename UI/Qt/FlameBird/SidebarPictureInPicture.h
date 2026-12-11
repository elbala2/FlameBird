/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/NonnullOwnPtr.h>
#include <LibGfx/Size.h>
#include <LibWebView/PictureInPictureWindow.h>

namespace Ladybird {

class BrowserWindow;
class RemoteView;

// FlameBird: Picture-in-Picture in the sidebar's media center, rather than in a window of its own.
NonnullOwnPtr<WebView::PictureInPictureWindow> create_sidebar_picture_in_picture(BrowserWindow&, RemoteView const& owner_view, u64 view_id, Gfx::IntSize video_size);

}
