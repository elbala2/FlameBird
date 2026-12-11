/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// FlameBird: Picture-in-Picture in the sidebar's media center.

#include <LibCompositing/PictureInPictureControls.h>
#include <UI/Qt/BrowserWindow.h>
#include <UI/Qt/PictureInPictureWindow.h>
#include <UI/Qt/FlameBird/SidebarPictureInPicture.h>
#include <UI/Qt/BrowserWindow.h>
#include <UI/Qt/TabBar.h>
#include <UI/Qt/TabBar.h>
#include <UI/Qt/WebContentView.h>
#include <UI/Qt/WindowScreenObserver.h>
#include <QApplication>
#include <QCloseEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QResizeEvent>
#include <QScreen>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>
#include <QWindow>
#if defined(AK_OS_MACOS)
#    include <UI/Qt/MacWindow.h>
#endif
#if defined(AK_OS_WINDOWS)
#    include <AK/Windows.h>
#endif
#if defined(AK_OS_LINUX)
#    include <UI/Qt/X11Window.h>
#endif

namespace Ladybird {

// A Picture-in-Picture preview embedded inside the sidebar's media center.
class SidebarPictureInPicture final : public WebView::PictureInPictureWindow {
public:
    AK_ALLOC_WITH_KMALLOC;

    SidebarPictureInPicture(BrowserWindow& window, RemoteView const& owner_view, u64 view_id, Gfx::IntSize video_size)
        : m_window(&window)
        , m_aspect_ratio(aspect_ratio(video_size))
    {
        m_container = new QWidget;
        m_container->setObjectName("FlameBirdSidebarPiP");
        auto* layout = new QVBoxLayout(m_container);
        layout->setContentsMargins(0, 0, 0, 0);

        m_screen_observer = new WindowScreenObserver(*m_container);
        auto view_initial_state = WebContentViewInitialState {
            .is_private = owner_view.is_private(),
            .maximum_frames_per_second = m_screen_observer->refresh_rate(),
            .display_id = m_screen_observer->display_id(),
            .high_dynamic_range_headroom = m_screen_observer->high_dynamic_range_headroom(),
            .owner_view_id = owner_view.view_id(),
            .is_tab = false,
        };
        m_view = new WebContentView(m_container, view_id, view_initial_state);
        m_screen_observer->on_device_pixel_ratio_change = [this] {
            m_view->set_device_pixel_ratio(m_screen_observer->device_pixel_ratio());
        };
        m_screen_observer->on_display_metadata_change = [this] {
            m_view->set_display_metadata(m_screen_observer->display_id(), m_screen_observer->refresh_rate(), m_screen_observer->high_dynamic_range_headroom());
        };
        m_view->set_follows_mouse_while_inactive(true);
        m_view->set_scales_frames_to_fit(true);
        m_view->enable_picture_in_picture_controls();
        m_view->on_picture_in_picture_control_activated = [this, owner_view_id = owner_view.view_id()](auto control) {
            switch (control) {
            case Compositing::PictureInPictureControl::BackToTab:
                if (auto* owner = RemoteView::find(owner_view_id); owner && owner->on_activate_tab)
                    owner->on_activate_tab();
                if (on_close)
                    on_close(VideoKeepsPlaying::Yes);
                break;
            case Compositing::PictureInPictureControl::Close:
                if (on_close)
                    on_close(VideoKeepsPlaying::No);
                break;
            }
        };
        layout->addWidget(m_view);

        m_window->tab_widget().set_sidebar_pip_widget(m_container, m_aspect_ratio);
    }

    virtual ~SidebarPictureInPicture() override
    {
        if (m_window && m_container)
            m_window->tab_widget().clear_sidebar_pip_widget(m_container);
        else if (m_container)
            m_container->deleteLater();
    }

    virtual Gfx::IntSize size() const override
    {
        auto w = m_container ? max(m_container->width(), 180) : 180;
        auto h = max(1, (w * m_aspect_ratio.height()) / max(1, m_aspect_ratio.width()));
        return { w, h };
    }

    virtual String handle() const override
    {
        return String::number(reinterpret_cast<uintptr_t>(m_container.data()));
    }

    virtual void hide() override
    {
        if (m_container)
            m_container->hide();
    }

    virtual void set_video_size(Gfx::IntSize video_size) override
    {
        m_aspect_ratio = aspect_ratio(video_size);
        if (m_window && m_container)
            m_window->tab_widget().set_sidebar_pip_aspect_ratio(m_aspect_ratio);
        if (on_resize)
            on_resize(size());
    }

private:
    QPointer<BrowserWindow> m_window;
    QPointer<QWidget> m_container;
    WebContentView* m_view { nullptr };
    WindowScreenObserver* m_screen_observer { nullptr };
    Gfx::IntSize m_aspect_ratio;
};

NonnullOwnPtr<WebView::PictureInPictureWindow> create_sidebar_picture_in_picture(BrowserWindow& window, RemoteView const& owner_view, u64 view_id, Gfx::IntSize video_size)
{
    return make<SidebarPictureInPicture>(window, owner_view, view_id, video_size);
}

}
