/*
 * Copyright (c) 2022-2023, Andreas Kling <andreas@ladybird.org>
 * Copyright (c) 2022, Matthew Costa <ucosty@gmail.com>
 * Copyright (c) 2022, Filiph Sandström <filiph.sandstrom@filfatstudios.com>
 * Copyright (c) 2023, Linus Groh <linusg@serenityos.org>
 * Copyright (c) 2024-2026, Sam Atkins <sam@ladybird.org>
 * Copyright (c) 2025, Simon Farre <simon.farre.cx@gmail.com>
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/Platform.h>
#include <AK/StdLibExtras.h>
#include <AK/TypeCasts.h>
#include <AK/Vector.h>
#include <LibCore/BrowserVersion.h>
#include <LibCore/EventLoop.h>
#include <LibWebView/Application.h>
#include <LibWebView/HistoryStore.h>
#include <LibWebView/URL.h>
#include <UI/Qt/Application.h>
#include <AK/ScopeGuard.h>
#include <UI/Qt/BackgroundTabLoader.h>
#include <UI/Qt/BookmarkStore.h>
#include <UI/Qt/BookmarksBar.h>
#include <UI/Qt/CommandBar.h>
#include <UI/Qt/CustomizeSidebar.h>
#include <LibURL/InternalURLs.h>
#include <UI/Qt/SidebarButtons.h>
#include <UI/Qt/SpaceColorPicker.h>
#include <UI/Qt/SpaceStore.h>
#include <UI/Qt/SpaceTheme.h>
#include <UI/Qt/BrowserWindow.h>
#include <UI/Qt/SpaceEditor.h>
#include <UI/Qt/SpaceIcons.h>
#include <UI/Qt/ChromeLayout.h>
#include <UI/Qt/ChromeStyle.h>
#include <UI/Qt/DevToolsBanner.h>
#include <UI/Qt/HubConnection.h>
#include <UI/Qt/Icon.h>
#include <UI/Qt/LadybirdButton.h>
#include <UI/Qt/Menu.h>
#include <UI/Qt/Motion.h>
#include <UI/Qt/Popover.h>
#include <UI/Qt/RemoteDownloads.h>
#include <UI/Qt/SessionStore.h>
#include <UI/Qt/StringUtils.h>
#include <UI/Qt/SystemAppearance.h>
#if defined(AK_OS_MACOS)
#    include <UI/Qt/MacWindow.h>
#endif
#include <UI/Qt/TabBar.h>
#include <UI/Qt/Theme.h>
#include <UI/Qt/WebContentView.h>
#include <UI/Qt/WheelInput.h>
#include <UI/Qt/WindowControlButton.h>

#include <QAbstractButton>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QColorDialog>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFocusEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPlatformSurfaceEvent>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScreen>
#include <QShortcut>
#include <QSurfaceFormat>
#include <QTabBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>
#include <QWindow>

#if defined(AK_OS_WINDOWS)
#    include <AK/Windows.h>
#    include <dwmapi.h>
#endif

namespace Ladybird {

static constexpr int LADYBIRD_MENU_WIDTH = 280;
static constexpr int WINDOW_RESIZE_BORDER_WIDTH = 6;
static constexpr int WINDOW_RESIZE_CORNER_WIDTH = WINDOW_RESIZE_BORDER_WIDTH * 2;
static constexpr int WINDOW_CORNER_RADIUS = 6;
static constexpr int MENU_BAR_LEADING_ROOM = 8;
#if defined(AK_OS_MACOS)
// NB: AppKit puts the traffic lights 10 px in, so they move this far to sit NATIVE_MACOS_WINDOW_CONTROLS_INSET in.
static constexpr int NATIVE_WINDOW_CONTROL_X_OFFSET = NATIVE_MACOS_WINDOW_CONTROLS_INSET - 10;
static constexpr int NATIVE_WINDOW_CONTROL_Y_OFFSET = NATIVE_MACOS_WINDOW_CONTROLS_INSET - 10;
#endif

// The widget in a tab that takes the focus when the tab is shown: an address being edited, or else whatever had the focus
// in the tab, or else the page.
static QWidget& focus_widget_for_tab(Tab& tab)
{
    if (auto* location_edit = tab.location_edit_with_parked_editing())
        return *location_edit;
    if (auto* tab_focus_widget = tab.focusWidget(); tab_focus_widget && tab.isAncestorOf(tab_focus_widget))
        return *tab_focus_widget;
    return tab.view();
}

// Whether the focus is in the address field of one of the window's tabs, whose focus ring then shows.
static bool focus_is_in_location_edit_of(QWidget const& window)
{
    auto* focus_widget = QApplication::focusWidget();
    return focus_widget && focus_widget->window() == &window && is<LocationEdit>(*focus_widget);
}

static bool is_empty_window_drag_region(QWidget const& widget, QPoint position)
{
    return widget.property(WINDOW_DRAG_REGION_PROPERTY).toBool() && widget.childAt(position) == nullptr;
}

static int visible_browser_window_count()
{
    int count = 0;
    for (auto* widget : QApplication::topLevelWidgets()) {
        if (as_if<BrowserWindow>(widget) && widget->isVisible())
            ++count;
    }
    return count;
}

FullscreenMode::FullscreenMode(BrowserWindow* window, ExclusiveAccessToast* toast)
    : QObject(window)
    , m_window(window)
    , m_toast(toast)
{
    connect(m_toast, &QPushButton::clicked, this, [this]() {
        exit(ExitInitiatedBy::UI);
    });
}

void FullscreenMode::exit(ExitInitiatedBy initiated_by, Tab const* requesting_tab)
{
    if (!is_api_fullscreen() || (requesting_tab && requesting_tab != m_fullscreen_tab))
        return;

    qApp->removeEventFilter(this);
    // NB: The tab is let go of first, so the window leaving full screen below doesn't end it a second time.
    auto* tab = exchange(m_fullscreen_tab, nullptr);
    // NB: The tab that went full screen is told it left, even when another tab is current by now.
    if (m_window->tab_index(tab) != -1) {
        if (initiated_by == ExitInitiatedBy::UI)
            tab->view().exit_fullscreen();
        tab->view().set_is_fullscreen(Web::ViewportIsFullscreen::No);
    }
    emit on_exit_fullscreen();
}

void FullscreenMode::enter(Tab* tab)
{
    // NB: One tab holds fullscreen at a time, and the window's state is restored for it before the next one takes it.
    if (m_fullscreen_tab && m_fullscreen_tab != tab)
        exit(ExitInitiatedBy::UI);

    // NB: Another request from the tab that holds fullscreen, such as from another of its frames, keeps the window
    //     state saved for the first one.
    if (m_fullscreen_tab == tab) {
        if (m_window->isFullScreen())
            entered_fullscreen();
        return;
    }

    qApp->installEventFilter(this);
    m_fullscreen_tab = tab;
    auto window_was_fullscreen = m_window->isFullScreen();
    m_window->enter_fullscreen();
    // NB: A window the user already made full screen has no state change to report, so the page gets it at once.
    if (window_was_fullscreen)
        entered_fullscreen();
}

void FullscreenMode::entered_fullscreen()
{
    // NB: The toast is only for a page that went full screen: Esc and a click on it leave the page's full screen, and
    //     neither leaves a window the user made full screen.
    if (!m_fullscreen_tab || m_window->tab_index(m_fullscreen_tab) == -1)
        return;
    m_fullscreen_tab->view().set_is_fullscreen(Web::ViewportIsFullscreen::Yes);
    update_toast_notice();
    // Let button float in place for 3 times the time it takes to animate it in place.
    m_debounce.start(*this, button_animation_time() * 3);
    m_toast->animate_show();
}

bool FullscreenMode::is_api_fullscreen() const
{
    return m_fullscreen_tab;
}

QString FullscreenMode::host() const
{
    if (!m_fullscreen_tab || m_window->tab_index(m_fullscreen_tab) == -1 || !m_fullscreen_tab->url().host().has_value())
        return {};
    return qstring_from_ak_string(m_fullscreen_tab->url().serialized_host());
}

void FullscreenMode::update_toast_notice()
{
    if (auto pointer_lock_host = m_window->pointer_lock_host(); pointer_lock_host.has_value())
        m_toast->set_notice(*pointer_lock_host, ExclusiveAccessToast::Notice::FullscreenAndPointerLock);
    else
        m_toast->set_notice(host(), ExclusiveAccessToast::Notice::Fullscreen);
}

void FullscreenMode::maybe_animate_show_exit_button(QPointF pos)
{
    u64 const mouse_y = static_cast<u64>(pos.y());
    u64 const threshold = static_cast<u64>(m_window->height() * 0.01);

    if (m_debounce.is_active()) {
        return;
    }

    // Display the button if the mouse is 1% from the top
    if (mouse_y <= threshold) {
        if (!m_toast->isVisible()) {
            m_debounce.start(*this, button_animation_time() * 3);
            m_toast->animate_show();
        }
    } else if (mouse_y > (threshold * 10) && m_toast->isVisible()) {
        // if the button has floated in, we want to hide it when leaving the top 10%
        m_toast->hide();
    }
}

bool FullscreenMode::eventFilter(QObject* obj, QEvent* event)
{
    ASSERT(is_api_fullscreen());
    // NB: A locked pointer has no cursor to bring to the top of the screen, or to take away from there.
    if (event->type() == QEvent::MouseMove && !m_window->pointer_lock_host().has_value()) {
        QMouseEvent* mouse_event = static_cast<QMouseEvent*>(event);
        maybe_animate_show_exit_button(m_window->mapFromGlobal(mouse_event->globalPosition().toPoint()));
    }

    return QObject::eventFilter(obj, event);
}

// NB: Clicking the toast leaves full screen too. A locked pointer has no cursor to click it with.
static constexpr int FULLSCREEN_TOAST_HEIGHT = 38;
static constexpr int FULLSCREEN_TOAST_TOP = 28;
static constexpr int FULLSCREEN_TOAST_PADDING = 18;
static constexpr int FULLSCREEN_TOAST_GAP = 10;
static constexpr int FULLSCREEN_TOAST_VISIBLE_MS = 3000;

static QFont fullscreen_toast_font(QFont font, QFont::Weight weight = QFont::Normal)
{
    font.setPixelSize(13);
    font.setWeight(weight);
    return font;
}

ExclusiveAccessToast::ExclusiveAccessToast(QWidget* parent)
    : QPushButton(parent)
{
#if defined(AK_OS_MACOS)
    // The web content view is a native QRhiWidget on macOS, so this overlay must also be native to remain above it.
    setAttribute(Qt::WA_NativeWindow);
#endif
    setAttribute(Qt::WA_TranslucentBackground);
    setAccessibleName("Exit full screen");
    setCursor(Qt::PointingHandCursor);
    hide();
    cast_floating_shadow(*this, FULLSCREEN_TOAST_HEIGHT / 2.0, FloatingShadowTone::Dark);
    m_widget_animation = new QPropertyAnimation(this, "pos", this);
    m_hide_timer = new QTimer(this);
    m_hide_timer->setSingleShot(true);
    m_hide_timer->setInterval(FULLSCREEN_TOAST_VISIBLE_MS);
    // NB: A toast under the pointer stays until the pointer leaves it, rather than for good.
    QObject::connect(m_hide_timer, &QTimer::timeout, this, [this] {
        if (underMouse())
            m_hide_timer->start();
        else
            hide();
    });
}

void ExclusiveAccessToast::set_notice(QString host, Notice notice)
{
    m_host = AK::move(host);
    m_notice = notice;
    setAccessibleName(notice == Notice::PointerLock ? QStringLiteral("Pointer locked") : QStringLiteral("Exit full screen"));
    // NB: A toast on display keeps its center as its text changes, as when the pointer lock ends while it shows.
    auto old_width = width();
    resize(sizeHint());
    if (isVisible() && m_widget_animation->state() != QAbstractAnimation::Running)
        move(x() + ((old_width - width()) / 2), y());
    else if (m_widget_animation->state() == QAbstractAnimation::Running)
        m_widget_animation->setEndValue(m_widget_animation->endValue().toPoint() + QPoint((old_width - width()) / 2, 0));
    update();
}

// What the site has, which follows its host if the toast names one.
QString ExclusiveAccessToast::message() const
{
    switch (m_notice) {
    case Notice::Fullscreen:
        return m_host.isEmpty() ? QStringLiteral("Full screen") : QStringLiteral(" is now full screen");
    case Notice::PointerLock:
        return m_host.isEmpty() ? QStringLiteral("This page has control of your pointer") : QStringLiteral(" has control of your pointer");
    case Notice::FullscreenAndPointerLock:
        return m_host.isEmpty() ? QStringLiteral("This page is full screen and has control of your pointer") : QStringLiteral(" is full screen and has control of your pointer");
    }
    VERIFY_NOT_REACHED();
}

QString ExclusiveAccessToast::action() const
{
    return m_notice == Notice::PointerLock ? QStringLiteral("Press Esc to show your cursor") : QStringLiteral("Press Esc to exit");
}

QSize ExclusiveAccessToast::sizeHint() const
{
    auto host_width = m_host.isEmpty() ? 0 : QFontMetrics(fullscreen_toast_font(font(), QFont::DemiBold)).horizontalAdvance(m_host);
    auto text_width = host_width + QFontMetrics(fullscreen_toast_font(font())).horizontalAdvance(message());
    auto action_width = QFontMetrics(fullscreen_toast_font(font())).horizontalAdvance(action());
    auto width = (2 * FULLSCREEN_TOAST_PADDING) + text_width + (2 * FULLSCREEN_TOAST_GAP) + 1 + action_width;
    // NB: The toast stays inside the window, see paintEvent().
    if (parentWidget())
        width = min(width, parentWidget()->width());
    return { width, FULLSCREEN_TOAST_HEIGHT };
}

void ExclusiveAccessToast::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    QRectF pill = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    painter.setPen(QPen(QColor(255, 255, 255, 26), 1));
    painter.setBrush(QColor(28, 28, 30));
    painter.drawRoundedRect(pill, pill.height() / 2, pill.height() / 2);

    auto x = FULLSCREEN_TOAST_PADDING;
    auto draw_text = [&](QString const& text, QFont const& font, QColor const& color) {
        painter.setFont(font);
        painter.setPen(color);
        auto width = QFontMetrics(font).horizontalAdvance(text);
        painter.drawText(QRect(x, 0, width, height()), Qt::AlignVCenter | Qt::AlignLeft, text);
        x += width;
    };
    // NB: A toast narrower than its notice elides the host, then the message, so that the action stays in view. The host
    //     keeps up to half of the room, so that the toast still names the site.
    auto host_font = fullscreen_toast_font(font(), QFont::DemiBold);
    auto text_font = fullscreen_toast_font(font());
    auto text_width = width() - (2 * FULLSCREEN_TOAST_PADDING) - (2 * FULLSCREEN_TOAST_GAP) - 1 - QFontMetrics(text_font).horizontalAdvance(action());
    auto message = this->message();
    auto host = m_host;
    auto full_host_width = QFontMetrics(host_font).horizontalAdvance(host);
    auto full_message_width = QFontMetrics(text_font).horizontalAdvance(message);
    if (text_width < full_host_width + full_message_width) {
        auto host_width = max(text_width - full_message_width, min(full_host_width, text_width / 2));
        host = QFontMetrics(host_font).elidedText(host, Qt::ElideMiddle, max(0, host_width));
        message = QFontMetrics(text_font).elidedText(message, Qt::ElideRight, max(0, text_width - QFontMetrics(host_font).horizontalAdvance(host)));
    }
    if (!host.isEmpty())
        draw_text(host, host_font, Qt::white);
    draw_text(message, text_font, Qt::white);

    x += FULLSCREEN_TOAST_GAP;
    painter.fillRect(QRect(x, (height() - 14) / 2, 1, 14), QColor(255, 255, 255, 64));
    x += 1 + FULLSCREEN_TOAST_GAP;
    draw_text(action(), fullscreen_toast_font(font()), QColor(0xd0, 0xd0, 0xd6));
}

void ExclusiveAccessToast::animate_show(QWidget const* anchor)
{
    auto container = parentWidget() ? parentWidget()->rect() : (screen() ? QRect({}, screen()->geometry().size()) : QRect {});
    if (anchor && parentWidget())
        container = QRect(anchor->mapTo(parentWidget(), QPoint(0, 0)), anchor->size());
    // NB: The toast is centered by the width it has for its notice, within what it is centered in.
    resize(min(sizeHint().width(), container.width()), FULLSCREEN_TOAST_HEIGHT);
    int const destination_x = container.x() + ((container.width() - width()) / 2);
    int const destination_y = container.y() + FULLSCREEN_TOAST_TOP;

    // NB: A toast already on display takes on its new notice where it is, and stays as long as a new one.
    if (isVisible()) {
        m_widget_animation->stop();
        move(destination_x, destination_y);
        m_hide_timer->start();
        return;
    }

    show();
    raise();
#if defined(AK_OS_MACOS)
    // NB: A native child can't show the page through its corners, so its view is rounded instead.
    round_appkit_view_corners(*this, FULLSCREEN_TOAST_HEIGHT / 2.0, QColor(255, 255, 255, 26));
#endif
    m_hide_timer->start();

    // The toast slides down into place, unless the system asks for less motion.
    m_widget_animation->stop();
    m_widget_animation->setDuration(SystemAppearance::prefers_reduced_motion() ? 0 : Motion::BASE);
    m_widget_animation->setStartValue(QPoint(destination_x, container.y() - height()));
    m_widget_animation->setEndValue(QPoint(destination_x, destination_y));
    m_widget_animation->setEasingCurve(Motion::enter_easing());
    m_widget_animation->start();
}

// Private windows have a dark icon of their own, so they are easy to tell apart in the taskbar.
static QIcon const& app_icon(WebView::IsPrivate is_private)
{
    static QIcon icon;
    static QIcon private_icon;
    auto& cached_icon = is_private == WebView::IsPrivate::Yes ? private_icon : icon;
    if (cached_icon.isNull()) {
        QPixmap pixmap;
        pixmap.load(is_private == WebView::IsPrivate::Yes ? ":/Icons/ladybird-private.png" : ":/Icons/ladybird.png");
        cached_icon = QIcon(pixmap);
    }
    return cached_icon;
}

BrowserWindow::BrowserWindow(Vector<URL::URL> const& initial_urls, IsPopupWindow is_popup_window, WebView::IsPrivate is_private, Optional<u64> hub_view_id, Optional<SessionWindowId> restored_session_window_id)
    : WebView::SettingsObserver(Application::settings())
    , m_is_private(is_private)
    , m_tabs_container(new TabWidget(is_private, this))
    , m_is_popup_window(is_popup_window)
{
    // NB: The toolbar is made before the rest of the window, so it learns of the session's downloads once it is all here.
    toolbar().update_downloads_button();

    // A restored window keeps the session row the store re-adopted for it.
    if (restored_session_window_id.has_value())
        m_session_window_id = restored_session_window_id;
    else
        register_window_with_session_store();

#if defined(AK_OS_MACOS)
    setWindowFlag(Qt::ExpandedClientAreaHint);
    setWindowFlag(Qt::NoTitleBarBackgroundHint);
    setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea, false);
#else
    set_client_side_decoration_flags(uses_client_side_decorations());

    // Wayland uses the window mask for input only, so the corners also need a transparent background.
    if (QGuiApplication::platformName().startsWith("wayland"))
        setAttribute(Qt::WA_TranslucentBackground);
#endif
    setAttribute(Qt::WA_OpaquePaintEvent, !testAttribute(Qt::WA_TranslucentBackground));
#if defined(AK_OS_MACOS)
    // NB: Qt would otherwise keep up to three window-sized surfaces for this window, and copy each whole surface from
    //     the previous one, while the page's own layer covers nearly all of them. With one surface, Qt repaints what
    //     the window server is reading, so the chrome above the page is shown from snapshots of the surface.
    setAttribute(Qt::WA_NativeWindow);
    auto surface_format = windowHandle()->format();
    surface_format.setSwapBehavior(QSurfaceFormat::SingleBuffer);
    windowHandle()->setFormat(surface_format);
    m_window_chrome_snapshots.emplace(*this, [this] {
        auto* tab = current_tab();
        return tab && tab->view().isVisible() ? tab->view().mapTo(this, QPoint {}).y() : 0;
    });
#endif
    setWindowIcon(app_icon(is_private));
    qApp->installEventFilter(this);
    update_window_border();

    m_tabs_container->on_vertical_tabs_toggle_requested = [this] {
        toggle_sidebar();
    };
    update_tabs_display();

    m_screen_observer = new WindowScreenObserver(*this);
    m_screen_observer->on_device_pixel_ratio_change = [this] {
        for_each_tab([this](auto& tab) {
            tab.view().set_device_pixel_ratio(m_screen_observer->device_pixel_ratio());
        });
    };
    m_screen_observer->on_display_metadata_change = [this] {
        for_each_tab([this](auto& tab) {
            tab.view().set_display_metadata(m_screen_observer->display_id(), m_screen_observer->refresh_rate(), m_screen_observer->high_dynamic_range_headroom());
        });
    };

    initialize_application_actions();
    initialize_application_menu();
    initialize_ladybird_menu();
    initialize_window_context_menu();
    update_chrome_style();

    m_toast = new ExclusiveAccessToast { this };
    m_fullscreen_mode = new FullscreenMode { this, m_toast };
    connect(m_fullscreen_mode, &FullscreenMode::on_exit_fullscreen, this, &BrowserWindow::exit_fullscreen);
    // NB: A page that keeps the pointer locked as it leaves full screen still tells of the lock.
    connect(m_fullscreen_mode, &FullscreenMode::on_exit_fullscreen, this, [this] {
        m_toast->hide();
        update_pointer_lock_toast();
    });

    // FlameBird: the sidebar shows the current space's switcher and bookmarks once the window is set up.
    QTimer::singleShot(0, this, [this] { spaces_changed(); });

    QObject::connect(m_tabs_container, &TabWidget::current_tab_changed, this, [this](int index) {
        auto* tab = m_tabs_container->tab(index);
        if (tab)
            update_window_title(tab->title());

        auto focus_was_in_location_edit = focus_is_in_location_edit_of(*this);
        set_current_tab(tab);
        if (tab) {
            auto& focus_widget = focus_widget_for_tab(*tab);
#if defined(AK_OS_MACOS)
            make_appkit_window_first_responder(focus_widget);
#endif
            focus_widget.setFocus();
            // NB: As the focus moves from one tab's address field to another's, their focus ring stays as it is.
            if (auto* location_edit = as_if<LocationEdit>(focus_widget); location_edit && focus_was_in_location_edit)
                location_edit->show_focus_ring_at_once();
        }
        fullscreen_mode().exit(FullscreenMode::ExitInitiatedBy::UI);
    });
    QObject::connect(m_tabs_container, &TabWidget::tab_close_requested, this, &BrowserWindow::request_to_close_tab);
    QObject::connect(m_tabs_container->tab_bar(), &QTabBar::tabMoved, this, [this](int, int) {
        sync_session_tab_order();
    });

    if (hub_view_id.has_value()) {
        create_new_tab(Web::HTML::ActivateTab::Yes, hub_view_id);
    } else {
        for (size_t i = 0; i < initial_urls.size(); ++i)
            create_new_tab((i == 0) ? Web::HTML::ActivateTab::Yes : Web::HTML::ActivateTab::No, TabLocation::end());
    }

    m_tabs_container->set_new_tab_action(Application::the().new_tab_action());

    auto* main_widget = new QWidget(this);
    auto* main_layout = new QVBoxLayout(main_widget);
    main_layout->setContentsMargins(0, 0, 0, 0);
    main_layout->setSpacing(0);
    if (m_is_popup_window == IsPopupWindow::Yes)
        initialize_popup_bar(*main_layout);
    main_layout->addWidget(m_tabs_container, 1);

    m_devtools_banner = new DevToolsBanner(main_widget);
    connect(m_devtools_banner, &DevToolsBanner::launch_client_requested, this, [] {
        HubConnection::the().async_launch_devtools_client();
    });
    connect(m_devtools_banner, &DevToolsBanner::disable_requested, this, [] {
        HubConnection::the().async_toggle_devtools_enabled();
    });
    m_devtools_banner->hide();
    main_layout->addWidget(m_devtools_banner);

    setCentralWidget(main_widget);
    setContextMenuPolicy(Qt::PreventContextMenu);

    // The first tab was made current before the tabs were in the window, so its focus never reached the window. Without
    // it, the window would give the focus to its first focusable widget once it is activated, rather than to the page.
    if (m_current_tab)
        focus_widget_for_tab(*m_current_tab).setFocus();

    if (Application::the().devtools_port().has_value())
        on_devtools_enabled();
}

BrowserWindow::~BrowserWindow()
{
    qApp->removeEventFilter(this);

    // NB: A window that goes away while a caller waits on its close check stands in the way of no close.
    if (auto on_complete = AK::move(m_window_close_preflight_on_complete)) {
        Core::deferred_invoke([on_complete = AK::move(on_complete)] {
            on_complete(true);
        });
    }
}

void BrowserWindow::initialize_application_actions()
{
    auto& application = Application::the();

    // Add all actions to the window itself. This allows shortcuts to activate when the system menu bar is not visible.
    application.add_global_application_actions(*this);

    // On Linux, Alt+number is the conventional shortcut for selecting a tab.
    Vector<Qt::KeyboardModifier, 2> tab_selection_modifiers { Qt::ControlModifier };
#if !defined(AK_OS_MACOS) && !defined(AK_OS_WINDOWS)
    tab_selection_modifiers.append(Qt::AltModifier);
#endif

    for (auto modifier : tab_selection_modifiers) {
        for (int i = 0; i < 8; ++i) {
            new QShortcut(QKeySequence(modifier | static_cast<Qt::Key>(Qt::Key_1 + i)), this, [this, i]() {
                if (m_tabs_container->count() > 1)
                    m_tabs_container->set_current_index(min(i, m_tabs_container->count() - 1));
            });
        }

        new QShortcut(QKeySequence(modifier | Qt::Key_9), this, [this]() {
            if (m_tabs_container->count() > 1)
                m_tabs_container->set_current_index(m_tabs_container->count() - 1);
        });
    }
}

void BrowserWindow::initialize_application_menu()
{
    setMenuBar(Application::the().create_application_menu_bar(Application::ForBrowserWindow::Yes));
    menuBar()->setObjectName("LadybirdMenuBar");

#if defined(AK_OS_MACOS)
    // Like any Mac app's Window menu, this one sits before the Help menu, and AppKit adds its own window commands to it.
    auto* window_menu = new QMenu("&Window", menuBar());
    menuBar()->insertMenu(Application::the().help_menu()->menuAction(), window_menu);

    auto* minimize_action = window_menu->addAction("Minimize");
    minimize_action->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_M));
    connect(minimize_action, &QAction::triggered, this, [this] { showMinimized(); });

    auto* zoom_action = window_menu->addAction("Zoom");
    connect(zoom_action, &QAction::triggered, this, [this] { toggle_window_maximized(); });

    register_windows_menu(*window_menu, *this);
#endif

    create_menu_bar_window_controls();
    update_menu_bar_visibility();
}

// The Ladybird menu holds what a window's own button is for: new tabs and windows, history, bookmarks and downloads,
// settings, and Ladybird itself. On macOS the menu bar holds everything else. Elsewhere the menu holds the rest too.
void BrowserWindow::initialize_ladybird_menu()
{
    auto& application = Application::the();

    m_ladybird_menu = new QMenu(this);
    m_ladybird_menu->setObjectName("LadybirdMenu");
    m_ladybird_menu->setMinimumWidth(LADYBIRD_MENU_WIDTH);

    m_ladybird_menu->addAction(application.new_tab_action());
    m_ladybird_menu->addAction(application.new_window_action());
    m_ladybird_menu->addAction(application.new_private_window_action());
    m_ladybird_menu->addAction(application.reopen_recently_closed_tab_action());
    if (m_is_private == WebView::IsPrivate::Yes) {
        auto* restart_private_session_action = m_ladybird_menu->addAction("Start a Fresh Private Session…");
        QObject::connect(restart_private_session_action, &QAction::triggered, this, [this] {
            if (m_current_tab)
                m_current_tab->show_private_session_popover();
        });
    }
    m_ladybird_menu->addSeparator();

    m_ladybird_menu->addMenu(application.history_menu());
    m_ladybird_menu->addMenu(application.bookmarks_menu());
    auto* downloads_action = add_menu_action(*m_ladybird_menu, "Downloads"sv, [this] {
        toolbar().show_downloads_popover();
    });
    set_shortcut_hint(*downloads_action, *application.open_downloads_action());
    m_ladybird_menu->addSeparator();

    m_ladybird_menu_zoom_row = new MenuZoomRow(*m_ladybird_menu, *application.zoom_out_action(), *application.reset_zoom_action(), *application.zoom_in_action(), toolbar().zoom_level_action());
    m_ladybird_menu->addAction(m_ladybird_menu_zoom_row);
    m_ladybird_menu->addAction(application.find_in_page_action());
    m_ladybird_menu->addSeparator();

    m_ladybird_menu->addAction(application.open_settings_action());
    m_ladybird_menu->addMenu(application.inspect_menu());
    m_ladybird_menu->addMenu(application.debug_menu());
    m_ladybird_menu->addMenu(application.help_menu());
    // NB: On macOS, the application menu has Quit.
#if !defined(AK_OS_MACOS)
    m_ladybird_menu->addAction(application.quit_action());
#endif

    m_tabs_container->ladybird_button().setMenu(m_ladybird_menu);
}

enum class TabLayoutChoice : u8 {
    AlongTheTop,
    DownTheLeftSide,
    DownTheRightSide,
    InTheSidebar,
};

static TabLayoutChoice tab_layout_choice(WebView::TabSettings const& tab_settings)
{
    if (!tab_settings.vertical_tabs_enabled)
        return TabLayoutChoice::AlongTheTop;
    if (tab_settings.everything_in_sidebar)
        return TabLayoutChoice::InTheSidebar;
    return tab_settings.vertical_tabs_position == WebView::VerticalTabsPosition::Right ? TabLayoutChoice::DownTheRightSide : TabLayoutChoice::DownTheLeftSide;
}

void BrowserWindow::initialize_window_context_menu()
{
    m_window_context_menu = new QMenu(this);

    auto* new_tab_action = m_window_context_menu->addAction("New &Tab");
    QObject::connect(new_tab_action, &QAction::triggered, this, &BrowserWindow::open_new_tab);

    m_reopen_closed_tab_action = m_window_context_menu->addAction("&Reopen Closed Tab");
    QObject::connect(m_reopen_closed_tab_action, &QAction::triggered, this, [this] {
        Application::the().reopen_recently_closed_tab(this);
    });

    m_window_context_menu->addSeparator();

    m_always_on_top_action = m_window_context_menu->addAction("Always on T&op");
    m_always_on_top_action->setCheckable(true);
    QObject::connect(m_always_on_top_action, &QAction::triggered, this, &BrowserWindow::set_always_on_top);

    m_window_context_menu->addSeparator();

    // The tab layouts of Settings, with the sidebar's side made part of the choice.
    auto* tab_layout_menu = m_window_context_menu->addMenu("Tab &Layout");
    m_tab_layout_actions = new QActionGroup(this);
    auto add_tab_layout = [&](char const* text, TabLayoutChoice choice) {
        auto* action = tab_layout_menu->addAction(text);
        action->setCheckable(true);
        action->setData(to_underlying(choice));
        m_tab_layout_actions->addAction(action);
        QObject::connect(action, &QAction::triggered, this, [choice] {
            auto tab_settings = Application::settings().tab_settings();
            tab_settings.vertical_tabs_enabled = choice != TabLayoutChoice::AlongTheTop;
            tab_settings.everything_in_sidebar = choice == TabLayoutChoice::InTheSidebar;
            if (choice == TabLayoutChoice::DownTheLeftSide)
                tab_settings.vertical_tabs_position = WebView::VerticalTabsPosition::Left;
            else if (choice == TabLayoutChoice::DownTheRightSide)
                tab_settings.vertical_tabs_position = WebView::VerticalTabsPosition::Right;
            Application::settings().set_tab_settings(tab_settings);
        });
    };
    add_tab_layout("Along the &Top", TabLayoutChoice::AlongTheTop);
    add_tab_layout("Down the &Left Side", TabLayoutChoice::DownTheLeftSide);
    add_tab_layout("Down the &Right Side", TabLayoutChoice::DownTheRightSide);
    add_tab_layout("In the &Sidebar", TabLayoutChoice::InTheSidebar);
    tab_layout_menu->addSeparator();
    tab_layout_menu->addAction("&Customize Tabs and Sidebar…", this, [this] { show_customize_sidebar(); });
}

void BrowserWindow::show_window_context_menu(QPoint global_position)
{
    // FlameBird: the sidebar has a menu of its own, which also holds the window's.
    if (m_tabs_container->sidebar_contains(global_position)) {
        show_sidebar_context_menu(global_position);
        return;
    }

    m_reopen_closed_tab_action->setEnabled(session().has_closed_units());
    m_always_on_top_action->setChecked(windowFlags().testFlag(Qt::WindowStaysOnTopHint));
    auto current_tab_layout = to_underlying(tab_layout_choice(Application::settings().tab_settings()));
    for (auto* action : m_tab_layout_actions->actions())
        action->setChecked(action->data().toInt() == current_tab_layout);

    execute_context_menu(*m_window_context_menu, global_position);
}

void BrowserWindow::update_tabs_display()
{
    if (m_is_popup_window == IsPopupWindow::Yes) {
        m_tabs_container->set_vertical_tabs_enabled(false);
        m_tabs_container->set_tab_bar_visible(false);
        if (m_customize_sidebar && m_customize_sidebar->isVisible())
            m_customize_sidebar->close();
        return;
    }

    auto const& settings = Application::settings().tab_settings();

    // Each window's sidebar stays open or collapsed as the user left it there. The setting is the state a new window
    // starts in, and every window takes it again when the layout changes, since that can open the sidebar to show it.
    // NB: With everything in the sidebar, the sidebar is on the left, beside the traffic lights.
    // FlameBird: with everything in the sidebar, the sidebar can be on either edge too.
    auto position = settings.vertical_tabs_position;
    SidebarLayout layout { settings.vertical_tabs_enabled, settings.everything_in_sidebar, position };
    if (m_sidebar_layout != layout) {
        m_sidebar_layout = layout;
        m_sidebar_expanded = settings.vertical_tabs_expanded;
    }

    // FlameBird: the auto-hidden sidebar is the open one, which floats over the page while it shows.
    auto autohide_sidebar = settings.autohide_sidebar && settings.vertical_tabs_enabled;
    m_tabs_container->set_vertical_tabs_enabled(settings.vertical_tabs_enabled);
    m_tabs_container->set_vertical_tabs_expanded(m_sidebar_expanded || autohide_sidebar);
    m_tabs_container->set_vertical_tabs_expand_on_hover(settings.vertical_tabs_expand_on_hover);
    m_tabs_container->set_vertical_tabs_position(position);
    m_tabs_container->set_everything_in_sidebar(settings.everything_in_sidebar);
    m_tabs_container->set_autohide(autohide_sidebar, settings.autohide_toolbar);
    m_tabs_container->set_sidebar_contents({ settings.show_essentials_as_icons, settings.show_sidebar_folders, settings.show_space_switcher, settings.show_sidebar_new_tab_button });
    m_tabs_container->tab_bar()->set_essentials_layout({ settings.essentials_max_columns, settings.essentials_fill_width, settings.essentials_centered, settings.essentials_tile_height });
    auto sidebar_buttons = parse_sidebar_button_rows(settings.sidebar_top_buttons, settings.sidebar_buttons);
    m_tabs_container->set_sidebar_buttons(AK::move(sidebar_buttons.top), AK::move(sidebar_buttons.foot));
    if (m_customize_sidebar && m_customize_sidebar->isVisible())
        m_customize_sidebar->refresh();
}

void BrowserWindow::trigger_sidebar_button(StringView id)
{
    auto& application = Application::the();
    if (id == "new-tab"sv)
        open_new_tab();
    else if (id == "bookmarks"sv)
        application.activate_or_open_tab_with_url(URL::about_bookmarks());
    else if (id == "history"sv)
        application.activate_or_open_tab_with_url(URL::about_history());
    else if (id == "all-tabs"sv)
        show_all_tabs();
    else if (id == "search-tabs"sv)
        application.search_tabs_action()->trigger();
    else if (id == "reopen-tab"sv)
        m_reopen_closed_tab_action->trigger();
    else if (id == "new-window"sv)
        application.new_window_action()->trigger();
    else if (id == "private-window"sv)
        application.new_private_window_action()->trigger();
    else if (id == "settings"sv)
        application.open_settings_action()->trigger();
    else if (id == "customize"sv)
        show_customize_sidebar();
}

void BrowserWindow::show_customize_sidebar()
{
    if (!m_customize_sidebar)
        m_customize_sidebar = new CustomizeSidebar(*this);
    m_customize_sidebar->open();
}

void BrowserWindow::toggle_sidebar()
{
    // FlameBird: the auto-hidden sidebar has nothing to collapse to, so the toggle shows it instead.
    if (auto const& settings = Application::settings().tab_settings(); settings.autohide_sidebar && settings.vertical_tabs_enabled) {
        m_tabs_container->reveal_autohidden_sidebar();
        return;
    }

    m_sidebar_expanded = !m_sidebar_expanded;
    m_tabs_container->set_vertical_tabs_expanded(m_sidebar_expanded);
    Application::the().update_vertical_tabs_action();

    auto tab_settings = Application::settings().tab_settings();
    tab_settings.vertical_tabs_expanded = m_sidebar_expanded;
    Application::settings().set_tab_settings(tab_settings);
}

void BrowserWindow::rebuild_bookmarks_menu()
{
    m_tabs_container->bookmarks_bar().rebuild();
    m_tabs_container->sidebar_bookmarks_bar().rebuild();
}

void BrowserWindow::on_devtools_enabled()
{
    m_devtools_banner->set_port(*Application::the().devtools_port());
    m_devtools_banner->show();
}

void BrowserWindow::on_devtools_disabled()
{
    m_devtools_banner->hide();
}

Tab& BrowserWindow::new_tab_from_url(URL::URL const& url, Web::HTML::ActivateTab activate_tab, TabLocation location)
{
    auto& tab = create_new_tab(activate_tab, location);
    tab.navigate(url);
    return tab;
}

void BrowserWindow::open_new_tab()
{
    // NB: With the focus already in the selected tab's address field, its focus ring moves to the new tab's field as it
    //     is, rather than fading in again.
    // FlameBird: the address box opens in the middle of the window, and the tab is only opened once there is somewhere
    //            to go. Asking for a new tab again while the box is open closes it.
    if (m_command_bar && m_command_bar->is_open()) {
        m_command_bar->close_bar();
        return;
    }
    if (auto* tab = current_tab(); tab && show_command_bar(*tab, true))
        return;
    auto focus_ring_transition = focus_is_in_location_edit_of(*this) ? Tab::FocusRingTransition::Immediate : Tab::FocusRingTransition::FadeIn;
    auto& tab = new_tab_from_url(Application::settings().new_tab_page_url(), Web::HTML::ActivateTab::Yes, TabLocation::end());
    tab.set_url_is_hidden(true);
    tab.focus_location_editor(focus_ring_transition);
}

void BrowserWindow::duplicate_tab(Tab& source_tab, Web::HTML::ActivateTab activate_tab, Optional<i32> history_step)
{
    // A tab that hasn't loaded keeps its history in the session store.
    Optional<WebView::SessionHistorySnapshot> history;
    if (source_tab.is_loaded())
        history = source_tab.view().session_history_snapshot();
    else if (auto session_tab_id = source_tab.session_tab_id(); session_tab_id.has_value())
        history = session().load_tab_history(*session_tab_id);
    auto fallback_url = source_tab.url();

    if (history.has_value() && history_step.has_value()) {
        auto step_index = history->used_steps.find_first_index(*history_step);
        if (!step_index.has_value())
            return;
        history->current_used_step_index = *step_index;

        auto top_level_entry = history->entries.last_matching([&](auto const& entry) { return entry.step <= *history_step; });
        if (top_level_entry.has_value())
            fallback_url = WebView::display_url_for_session_history_entry(*top_level_entry);
    }

    auto& duplicate = create_new_tab(activate_tab, TabLocation::after_tab(source_tab));
    if (!history.has_value() || duplicate.view().restore_session_history_from_snapshot(history.release_value()).is_error())
        duplicate.navigate(fallback_url);
}

void BrowserWindow::open_history_entry_in_new_tab(Tab& source_tab, int delta, Web::HTML::ActivateTab activate_tab)
{
    if (auto step = source_tab.view().history_step_at_delta(delta); step.has_value())
        duplicate_tab(source_tab, activate_tab, *step);
}

void BrowserWindow::restore_tabs(Vector<RestoredSessionTab> const& tabs, i64 active_tab_index)
{
    if (tabs.is_empty())
        return;

    // The first tab a strip gets becomes its current tab, so the active tab goes in first, at what's then index 0, and
    // every other tab goes in around it at its own index.
    auto active_index = static_cast<size_t>(clamp<i64>(active_tab_index, 0, static_cast<i64>(tabs.size()) - 1));
    create_restored_tab(tabs[active_index], 0, false);
    for (size_t i = 0; i < tabs.size(); ++i) {
        if (i != active_index)
            // FlameBird: the essentials too wait to be selected before they load, as they are shown closed until then.
            create_restored_tab(tabs[i], static_cast<int>(i), true);
    }
}

SessionStore& BrowserWindow::session() const
{
    return Application::session_store(m_is_private);
}

Optional<WebView::HistoryEntry> BrowserWindow::history_entry_for_url(URL::URL const& url) const
{
    if (m_is_private == WebView::IsPrivate::Yes)
        return {};
    return Application::history_store().entry_for_url(url);
}

// A tab that hasn't loaded shows the favicon that browsing history has for its page, or else the one that the pages of
// its origin most likely share, as the user often opens pages of a site that they haven't visited yet.
QIcon BrowserWindow::favicon_for_unloaded_tab(URL::URL const& url, Optional<WebView::HistoryEntry> const& entry) const
{
    if (m_is_private == WebView::IsPrivate::Yes)
        return {};
    auto favicon_png = entry.has_value() ? entry->favicon_png : Optional<ByteBuffer> {};
    if (!favicon_png.has_value())
        favicon_png = Application::history_store().favicon_for_origin(url);
    if (!favicon_png.has_value())
        return {};
    return favicon_from_png(favicon_png->bytes(), TAB_ICON_SIZE);
}

Tab& BrowserWindow::create_restored_tab(RestoredSessionTab const& restored, int index, bool defer)
{
    if (defer) {
        // Until the tab loads, it shows what browsing history knows about its page.
        auto entry = history_entry_for_url(restored.url);
        DeferredTab deferred_tab {
            .session_tab_id = restored.tab_id,
            .url = restored.url,
            .title = entry.has_value() && entry->title.has_value() ? qstring_from_ak_string(*entry->title) : qstring_from_ak_string(restored.url.serialize()),
            .favicon = favicon_for_unloaded_tab(restored.url, entry),
            .history = {},
            .discarded_tab_state_id = {},
            .first_load = {},
        };
        auto* tab = new Tab(this, AK::move(deferred_tab));
        tab->set_pinned(restored.pinned);
        m_tabs_container->insert_tab(index, tab, tab->title());
        initialize_tab(tab);
        tab_title_changed(m_tabs_container->index_of(tab), tab->title());
        return *tab;
    }

    auto* tab = new Tab(this);
    // The tab already has a row, so initialize_tab() doesn't register a new one.
    tab->set_session_tab_id(restored.tab_id);
    tab->set_pinned(restored.pinned);

    if (!m_current_tab)
        set_current_tab(tab);
    m_tabs_container->insert_tab(index, tab, "New Tab");
    initialize_tab(tab);

    auto history = session().load_tab_history(restored.tab_id);
    if (!history.has_value() || tab->view().restore_session_history_from_snapshot(history.release_value()).is_error())
        tab->navigate(restored.url);
    return *tab;
}

Tab& BrowserWindow::create_new_tab(Web::HTML::ActivateTab activate_tab, Optional<u64> hub_view_id)
{
    cancel_window_close_preflight();
    if (!hub_view_id.has_value())
        return create_new_tab(activate_tab, TabLocation::end());

    auto* tab = new Tab(this, hub_view_id);

    // FIXME: Merge with other overload
    if (m_current_tab == nullptr) {
        set_current_tab(tab);
    }

    m_tabs_container->add_tab(tab, "New Tab");
    if (activate_tab == Web::HTML::ActivateTab::Yes)
        m_tabs_container->set_current_tab(tab);

    initialize_tab(tab);
    return *tab;
}

FullscreenMode& BrowserWindow::fullscreen_mode()
{
    return *m_fullscreen_mode;
}

// NB: Only the current tab can have the pointer locked, as the others have no focus.
Optional<QString> BrowserWindow::pointer_lock_host() const
{
    if (!m_current_tab)
        return {};
    return m_current_tab->view().pointer_lock_host();
}

void BrowserWindow::did_change_pointer_lock(Tab& tab)
{
    if (&tab == m_current_tab)
        update_pointer_lock_toast();
}

// NB: The user is told which site has control of the pointer, and how to take it back, as the cursor disappears.
void BrowserWindow::update_pointer_lock_toast()
{
    auto host = pointer_lock_host();
    // NB: A locked pointer has no cursor to click the toast with, so its wheel turns go to the page under the toast.
    m_toast->setAttribute(Qt::WA_TransparentForMouseEvents, host.has_value());
    if (fullscreen_mode().is_api_fullscreen()) {
        fullscreen_mode().update_toast_notice();
        if (host.has_value())
            m_toast->animate_show();
        return;
    }
    if (host.has_value()) {
        m_toast->set_notice(*host, ExclusiveAccessToast::Notice::PointerLock);
        m_toast->animate_show(&m_current_tab->view());
    } else if (m_toast->notice() == ExclusiveAccessToast::Notice::PointerLock) {
        m_toast->hide();
    }
}

bool BrowserWindow::uses_client_side_decorations()
{
    return !use_native_macos_window_controls() && Application::settings().config_variable_as_bool(WebView::ConfigVariableID::UseClientSideWindowDecorations);
}

bool BrowserWindow::has_chrome_in_titlebar()
{
    return use_native_macos_window_controls() || uses_client_side_decorations();
}

Tab& BrowserWindow::create_new_tab(Web::HTML::ActivateTab activate_tab, TabLocation location, Optional<SessionStore::ReopenedTab> reopened)
{
    cancel_window_close_preflight();
    return insert_new_tab(*new Tab(this), activate_tab, location, AK::move(reopened));
}

Tab& BrowserWindow::create_deferred_tab(Variant<URL::URL, Web::HTML::PreparedNavigationDescriptor> first_load, TabLocation location)
{
    // NB: The first tab of a window becomes its current tab, which loads at once.
    if (!m_current_tab) {
        auto& tab = create_new_tab(Web::HTML::ActivateTab::Yes, location);
        first_load.visit(
            [&](URL::URL const& url) { tab.navigate(url); },
            [&](Web::HTML::PreparedNavigationDescriptor& navigation) { tab.view().load(AK::move(navigation)); });
        return tab;
    }

    cancel_window_close_preflight();

    auto url = first_load.visit(
        [](URL::URL const& url) { return url; },
        [](Web::HTML::PreparedNavigationDescriptor const& navigation) { return navigation.url; });

    // Until the tab loads, it shows what browsing history knows about its page.
    auto entry = history_entry_for_url(url);
    DeferredTab deferred_tab {
        .session_tab_id = {},
        .url = url,
        .title = entry.has_value() && entry->title.has_value() ? qstring_from_ak_string(*entry->title) : qstring_from_ak_string(url.serialize()),
        .favicon = favicon_for_unloaded_tab(url, entry),
        .history = {},
        .discarded_tab_state_id = {},
        .first_load = AK::move(first_load),
    };
    auto& tab = insert_new_tab(*new Tab(this, AK::move(deferred_tab)), Web::HTML::ActivateTab::No, location, {});
    tab_title_changed(m_tabs_container->index_of(&tab), tab.title());
    tab_favicon_changed(m_tabs_container->index_of(&tab), tab.favicon());
    return tab;
}

Tab& BrowserWindow::insert_new_tab(Tab& new_tab, Web::HTML::ActivateTab activate_tab, TabLocation location, Optional<SessionStore::ReopenedTab> reopened)
{
    auto* tab = &new_tab;

    if (m_current_tab == nullptr) {
        set_current_tab(tab);
    }

    auto insertion_index = m_tabs_container->count();
    switch (location.kind()) {
    case TabLocation::Kind::End:
        break;
    case TabLocation::Kind::AfterCurrentTab:
        insertion_index = constrain_insertion_index(m_tabs_container->current_index() + 1, false);
        // Tabs opened in the background line up after the current tab in the order they were opened.
        if (activate_tab == Web::HTML::ActivateTab::No) {
            while (insertion_index < m_tabs_container->count() && m_background_tabs_from_current_tab.contains([&](auto const& background_tab) { return background_tab == m_tabs_container->tab(insertion_index); }))
                ++insertion_index;
        }
        break;
    case TabLocation::Kind::AfterTab:
        if (auto* source_tab = location.tab(); source_tab) {
            if (auto source_tab_index = tab_index(source_tab); source_tab_index != -1)
                insertion_index = source_tab_index + 1;
        }
        break;
    case TabLocation::Kind::AtIndex:
        insertion_index = location.index();
        break;
    }
    // A new tab is unpinned, so it never lands inside the pinned group.
    m_tabs_container->insert_tab(constrain_insertion_index(insertion_index, false), tab, "New Tab");

    if (activate_tab == Web::HTML::ActivateTab::Yes)
        m_tabs_container->set_current_tab(tab);
    else if (location.kind() == TabLocation::Kind::AfterCurrentTab)
        m_background_tabs_from_current_tab.append(tab);

    initialize_tab(tab, AK::move(reopened));

    return *tab;
}

void BrowserWindow::initialize_tab(Tab* tab, Optional<SessionStore::ReopenedTab> reopened)
{
    if (m_session_window_id.has_value() && !tab->session_tab_id().has_value()) {
        auto insertion_index = tab_index(tab);
        SessionStore::TabOpened opened {
            .window_id = m_session_window_id,
            // NB: A tab that hasn't loaded reports no history, so the session store knows its page only from here.
            .initial_url = reopened.has_value() ? reopened->active_url : (tab->is_loaded() ? URL::URL {} : tab->url()),
            .insertion_index = insertion_index >= 0 ? Optional<i64> { insertion_index } : Optional<i64> {},
            .is_active = m_current_tab == tab ? SessionStore::IsActive::Yes : SessionStore::IsActive::No,
        };
        auto session_tab_id = session().tab_opened(AK::move(opened), AK::move(reopened));
        if (session_tab_id.is_error())
            dbgln("Unable to register the new tab with the session store: {}", session_tab_id.error());
        else
            tab->set_session_tab_id(session_tab_id.value());
    }

    QObject::connect(tab, &Tab::title_changed, this, &BrowserWindow::tab_title_changed);
    QObject::connect(tab, &Tab::url_changed, this, [this] {
        update_popup_bar();
    });
    QObject::connect(tab, &Tab::favicon_changed, this, &BrowserWindow::tab_favicon_changed);
    QObject::connect(tab, &Tab::audio_state_changed, this, &BrowserWindow::tab_audio_state_changed);
    QObject::connect(tab, &Tab::capture_in_use_changed, this, [this] {
        m_tabs_container->tab_bar()->update_capture_indicators();
    });
    QObject::connect(tab, &Tab::loading_changed, this, [this] {
        m_tabs_container->tab_bar()->update_loading_ring_animation();
    });

    if (tab->is_loaded())
        initialize_tab_view(tab);
    else
        QObject::connect(tab, &Tab::loaded, this, [this, tab] { initialize_tab_view(tab); }, Qt::SingleShotConnection);

    initialize_tab_buttons(tab);
    update_popup_bar();
}

void BrowserWindow::initialize_tab_view(Tab* tab)
{
    QObject::connect(&tab->view(), &WebContentView::urls_dropped, this, [this](auto& dropped_urls) {
        Vector<URL::URL> urls;
        for (auto const& dropped_url : dropped_urls) {
            if (auto url = ak_url_from_qurl(dropped_url); url.has_value())
                urls.append(url.release_value());
        }
        if (urls.is_empty())
            return;

        m_current_tab->view().load_from_user_input(urls[0]);

        for (size_t i = 1; i < urls.size(); ++i) {
            auto const& url = urls[i];
            if (WebView::is_url_handled_internally(url))
                new_tab_from_url(url, Web::HTML::ActivateTab::No, TabLocation::end());
            else
                m_current_tab->view().open_url_in_new_tab(url, Web::HTML::ActivateTab::No);
        }
    });

    tab->view().on_open_new_view = [this](auto activate_tab, Web::HTML::WebViewHints hints, u64 hub_view_id) {
        if (hints.popup) {
            auto cascaded_configuration = Application::the().configuration_for_new_window();
            WindowConfiguration configuration {
                .x = hints.screen_x.has_value() ? hints.screen_x : cascaded_configuration.x,
                .y = hints.screen_y.has_value() ? hints.screen_y : cascaded_configuration.y,
            };
            auto& window = Application::the().new_window({}, configuration, IsPopupWindow::Yes, m_is_private, hub_view_id);
            window.place_popup_window(hints, *screen());
            return;
        }
        create_new_tab(activate_tab, hub_view_id);
    };
}

void BrowserWindow::uninitialize_tab(Tab* tab)
{
    QObject::disconnect(tab, nullptr, this, nullptr);
    if (tab->is_loaded())
        QObject::disconnect(&tab->view(), nullptr, this, nullptr);
}

void BrowserWindow::adopt_tab(Tab& tab, int index)
{
    cancel_window_close_preflight();

    // A tab keeps its pin in its new window, inside that window's matching group.
    index = constrain_insertion_index(index, tab.is_pinned());

    tab.set_window(*this);
    m_tabs_container->insert_tab(index, &tab, "New Tab");
    if (tab.is_loaded())
        tab.view().finish_window_move();
    if (!m_session_window_id.has_value())
        register_window_with_session_store();
    auto moved_tab_id = tab.session_tab_id();
    initialize_tab(&tab);
    tab_title_changed(index, tab.title());

    if (moved_tab_id.has_value()) {
        if (m_session_window_id.has_value()) {
            SessionStore::TabMoved moved {
                .tab_id = *moved_tab_id,
                .new_window_id = *m_session_window_id,
                .ordinal = index,
            };
            session().tab_moved(AK::move(moved));
            sync_session_tab_order();
        } else {
            // The source window's reported order no longer includes this tab; it must leave
            // tracking rather than stay mapped there.
            session().tab_detached(*moved_tab_id);
            tab.clear_session_tab_id();
        }
    }

    if (tab.is_loaded()) {
        tab.view().set_device_pixel_ratio(m_screen_observer->device_pixel_ratio());
        tab.view().set_display_metadata(m_screen_observer->display_id(), m_screen_observer->refresh_rate(), m_screen_observer->high_dynamic_range_headroom());
    }

    m_tabs_container->set_current_tab(&tab);
}

void BrowserWindow::move_tab_to_window(int index, BrowserWindow& target_window, int target_index)
{
    if (index < 0 || index >= m_tabs_container->count())
        return;

    if (&target_window == this) {
        if (target_index > index)
            --target_index;
        target_index = clamp(target_index, 0, m_tabs_container->count() - 1);
        move_tab(index, target_index);
        return;
    }

    if (is_private() != target_window.is_private())
        return;

    cancel_window_close_preflight();

    auto* tab = m_tabs_container->tab(index);
    if (tab->is_loaded())
        tab->view().prepare_for_window_move();
    uninitialize_tab(tab);
    m_tabs_container->take_tab(index);
    if (m_current_tab == tab)
        set_current_tab(m_tabs_container->count() > 0 ? m_tabs_container->tab(m_tabs_container->current_index()) : nullptr);

    target_window.adopt_tab(*tab, target_index);
    sync_session_tab_order();

    if (m_tabs_container->count() == 0)
        close();
}

// FlameBird: a tab dropped on a sidebar folder becomes a bookmark in that folder, whose open page it stays. It leaves
// the tab strip while another tab is selected, as Zen's folders keep their tabs.
void BrowserWindow::file_tab_in_folder(Tab& tab, String const& folder_id)
{
    auto folder = Application::bookmark_store().find_item_by_id(folder_id);
    if (!folder.has_value() || !folder->is_folder())
        return;
    file_tab_in_folder_at(tab, folder_id, folder->folder().children.size());
}

// The space's top level, where the pinned tabs go: the space's own folder, or else the bookmarks' top level.
static Optional<String> space_top_level_folder_id(BrowserWindow const& window)
{
    return window.tab_widget().tab_bar()->sidebar_folders().root_folder_id();
}

bool BrowserWindow::can_pin_tab_to_space(Tab const& tab) const
{
    if (tab.is_pinned() || m_is_popup_window == IsPopupWindow::Yes || is_private() == WebView::IsPrivate::Yes)
        return false;
    if (m_tabs_container->tab_bar()->tab_layout() == TabLayout::Horizontal)
        return false;
    // A tab that already is a bookmark of the space's top level is pinned.
    if (auto const& entry_id = tab.folder_entry_id(); entry_id.has_value()) {
        auto& store = Application::bookmark_store();
        auto top_level = space_top_level_folder_id(*this);
        auto folder = top_level.has_value() ? store.find_item_by_id(*top_level) : Optional<BookmarkItem const&> {};
        auto const& siblings = folder.has_value() && folder->is_folder() ? folder->folder().children : store.root_items();
        if (any_of(siblings, [&](auto const& item) { return item.id == *entry_id; }))
            return false;
    }
    return true;
}

void BrowserWindow::pin_tab_to_space(Tab& tab)
{
    if (!can_pin_tab_to_space(tab))
        return;
    auto& store = Application::bookmark_store();
    auto top_level = space_top_level_folder_id(*this);
    if (top_level.has_value()) {
        auto folder = store.find_item_by_id(*top_level);
        if (!folder.has_value() || !folder->is_folder())
            top_level = {};
    }
    // The pinned tabs come first, in the order they were pinned, before the space's folders.
    auto const& siblings = top_level.has_value() ? store.find_item_by_id(*top_level)->folder().children : store.root_items();
    size_t index = 0;
    while (index < siblings.size() && siblings[index].is_bookmark())
        ++index;
    // The folders' list shows the pinned tabs, so it is shown.
    if (auto settings = Application::settings().tab_settings(); !settings.show_sidebar_folders) {
        settings.show_sidebar_folders = true;
        Application::settings().set_tab_settings(settings);
    }
    file_tab_in_folder_at(tab, top_level, index);
}

void BrowserWindow::close_essential(Tab& tab)
{
    if (!tab.is_pinned() || tab_index(&tab) < 0 || !tab.is_loaded())
        return;
    cancel_window_close_preflight();

    // The selection moves off the essential first: to the first plain tab, or else to a new one.
    if (&tab == m_current_tab) {
        if (pinned_tab_count() < m_tabs_container->count())
            activate_first_unpinned_tab();
        else
            create_new_tab(Web::HTML::ActivateTab::Yes, TabLocation::end());
        if (&tab == m_current_tab)
            return;
    }

    // The page goes, rather than being kept for later as a discarded tab is, and the essential starts again on its own
    // page once it is selected.
    auto index = tab_index(&tab);
    auto url = tab.pinned_url().value_or(tab.url());
    auto entry = history_entry_for_url(url);
    DeferredTab deferred_tab {
        .session_tab_id = tab.session_tab_id(),
        .url = url,
        .title = tab.title().isEmpty() && entry.has_value() && entry->title.has_value() ? qstring_from_ak_string(*entry->title) : tab.title(),
        .favicon = tab.favicon().isNull() ? favicon_for_unloaded_tab(url, entry) : tab.favicon(),
        .history = {},
        .discarded_tab_state_id = {},
        .first_load = url,
    };
    auto* closed_tab = new Tab(this, AK::move(deferred_tab));
    closed_tab->set_pinned(true);
    closed_tab->set_pinned_url(tab.pinned_url());
    closed_tab->set_essential_id(tab.essential_id());
    for (auto& background_tab : m_background_tabs_from_current_tab) {
        if (background_tab == &tab)
            background_tab = closed_tab;
    }
    for (int i = 0; i < m_tabs_container->count(); ++i) {
        if (auto* other_tab = m_tabs_container->tab(i))
            other_tab->did_replace_tab(tab, *closed_tab);
    }
    // NB: The session keeps the essential's row, which the stand-in takes over.
    tab.clear_session_tab_id();
    uninitialize_tab(&tab);
    m_tabs_container->replace_tab(index, closed_tab);
    initialize_tab(closed_tab);
    tab_title_changed(index, closed_tab->title());
    tab_favicon_changed(index, closed_tab->favicon());
    tab.deleteLater();
    m_tabs_container->tab_bar()->update();
}

void BrowserWindow::unpin_folder_entry(String const& bookmark_id)
{
    auto& store = Application::bookmark_store();
    auto item = store.find_item_by_id(bookmark_id);
    if (!item.has_value() || !item->is_bookmark())
        return;
    auto* tab = folder_entry_tab(bookmark_id);
    if (tab) {
        m_folder_tabs.remove(bookmark_id);
        tab->set_folder_entry_id({});
        if (tab_index(tab) < 0)
            unpark_folder_tab(*tab);
    } else {
        tab = &new_tab_from_url(item->bookmark().url, Web::HTML::ActivateTab::Yes, TabLocation::end());
    }
    store.remove_item(bookmark_id);
    if (tab && tab_index(tab) >= 0)
        m_tabs_container->set_current_tab(tab);
    folder_entries_changed();
}

void BrowserWindow::file_tab_in_folder_at(Tab& tab, Optional<String> const& folder_id, size_t index)
{
    if (tab.is_pinned() || tab_index(&tab) < 0)
        return;

    auto& store = Application::bookmark_store();
    auto target_folder_id = folder_id.has_value() ? Optional<String const&> { *folder_id } : Optional<String const&> {};

    // A tab that already is a folder's entry moves to its new folder with its bookmark.
    if (auto const& entry_id = tab.folder_entry_id(); entry_id.has_value() && store.find_item_by_id(*entry_id).has_value()) {
        store.move_item(*entry_id, target_folder_id, index);
    } else {
        auto url = tab.url();
        auto title = tab.title().isEmpty() ? Optional<String> {} : Optional<String> { ak_string_from_qstring(tab.title()) };
        auto favicon_hash = tab.is_loaded() ? tab.view().favicon_hash() : Optional<String> {};
        auto id = store.add_bookmark(AK::move(url), AK::move(title), AK::move(favicon_hash), target_folder_id);
        // The bookmark is added at the end, and moves to its place.
        store.move_item(id, target_folder_id, index);
        tab.set_folder_entry_id(id);
        m_folder_tabs.set(id, &tab);
    }

    if (&tab == m_current_tab) {
        // The selection moves on to a neighbouring tab, and the filed tab is parked once it is no longer selected.
        auto index = tab_index(&tab);
        if (m_tabs_container->count() == 1)
            create_new_tab(Web::HTML::ActivateTab::Yes, TabLocation::end());
        else
            m_tabs_container->set_current_index(index + 1 < m_tabs_container->count() ? index + 1 : index - 1);
    } else {
        park_folder_tab(tab);
    }
    folder_entries_changed();
}

void BrowserWindow::open_folder_entry(String const& bookmark_id)
{
    if (auto* tab = folder_entry_tab(bookmark_id)) {
        if (tab_index(tab) >= 0)
            m_tabs_container->set_current_tab(tab);
        else
            unpark_folder_tab(*tab);
        tab->view().setFocus();
        return;
    }

    auto item = Application::bookmark_store().find_item_by_id(bookmark_id);
    if (!item.has_value() || !item->is_bookmark())
        return;
    auto& tab = new_tab_from_url(item->bookmark().url, Web::HTML::ActivateTab::Yes, TabLocation::end());
    tab.set_folder_entry_id(bookmark_id);
    m_folder_tabs.set(bookmark_id, &tab);
    folder_entries_changed();
}

void BrowserWindow::close_folder_entry(String const& bookmark_id)
{
    auto* tab = folder_entry_tab(bookmark_id);
    if (!tab)
        return;
    m_folder_tabs.remove(bookmark_id);
    tab->set_folder_entry_id({});
    if (auto index = tab_index(tab); index >= 0) {
        // The window stays open with a new tab, rather than closing with its last one.
        if (m_tabs_container->count() == 1)
            create_new_tab(Web::HTML::ActivateTab::Yes, TabLocation::end());
        definitely_close_tab(tab_index(tab));
    } else {
        tab->deleteLater();
    }
    folder_entries_changed();
}

Tab* BrowserWindow::folder_entry_tab(StringView bookmark_id) const
{
    for (auto const& [id, tab] : m_folder_tabs) {
        if (id == bookmark_id)
            return tab.data();
    }
    return nullptr;
}

void BrowserWindow::prune_folder_entries()
{
    auto& store = Application::bookmark_store();
    Vector<String> gone;
    for (auto const& [id, tab] : m_folder_tabs) {
        if (!tab || !store.find_item_by_id(id).has_value())
            gone.append(id);
    }
    for (auto const& id : gone) {
        auto tab = m_folder_tabs.take(id).value_or(nullptr);
        if (!tab)
            continue;
        tab->set_folder_entry_id({});
        if (tab_index(tab) < 0) {
            unpark_folder_tab(*tab);
        }
    }
}

bool BrowserWindow::park_tab(Tab& tab)
{
    auto index = tab_index(&tab);
    if (index < 0 || &tab == m_current_tab || m_tabs_container->count() <= 1)
        return false;

    if (!m_parked_folder_tabs) {
        m_parked_folder_tabs = new QWidget(this);
        m_parked_folder_tabs->setObjectName("FlameBirdParkedTabs");
        m_parked_folder_tabs->hide();
    }

    // NB: An essential's page is kept by its session row, which the tab gives up while it is parked.
    if (tab.is_pinned())
        tab.set_pinned_url(tab.pinned_url());

    if (tab.is_loaded())
        tab.view().prepare_for_window_move();
    uninitialize_tab(&tab);
    // NB: The session store forgets the tab while it is out of the strip; its folder or space remembers its page.
    if (auto session_tab_id = tab.session_tab_id(); session_tab_id.has_value()) {
        session().tab_detached(*session_tab_id);
        tab.clear_session_tab_id();
    }
    m_tabs_container->take_tab(index);
    tab.setParent(m_parked_folder_tabs);
    tab.hide();
    sync_session_tab_order();
    return true;
}

void BrowserWindow::restore_parked_tab(Tab& tab)
{
    if (tab_index(&tab) >= 0)
        return;
    auto pinned_url = tab.is_pinned() ? tab.pinned_url() : Optional<URL::URL> {};
    adopt_tab(tab, m_tabs_container->count());
    tab.show();
    if (pinned_url.has_value())
        tab.set_pinned_url(pinned_url);
}

void BrowserWindow::park_folder_tab(Tab& tab)
{
    if (park_tab(tab))
        folder_entries_changed();
}

void BrowserWindow::unpark_folder_tab(Tab& tab)
{
    restore_parked_tab(tab);
    folder_entries_changed();
}

String BrowserWindow::current_space_id() const
{
    auto& store = Application::space_store();
    if (!m_current_space_id.is_empty() && store.find(m_current_space_id).has_value())
        return m_current_space_id;
    return store.current_space_id();
}

static Vector<SavedSpaceTab> saved_space_tabs(Vector<QPointer<Tab>> const& tabs)
{
    Vector<SavedSpaceTab> saved;
    for (auto const& tab : tabs) {
        if (!tab)
            continue;
        saved.append({
            .url = tab->url(),
            .title = tab->title().isEmpty() ? Optional<String> {} : Optional<String> { ak_string_from_qstring(tab->title()) },
            .pinned = tab->is_pinned(),
            .pinned_url = tab->is_pinned() ? tab->pinned_url() : Optional<URL::URL> {},
        });
    }
    return saved;
}

void BrowserWindow::switch_to_space(String const& space_id)
{
    auto& store = Application::space_store();
    auto target = store.find(space_id);
    auto leaving = current_space_id();
    if (!target.has_value() || leaving == space_id)
        return;
    // NB: The target's saved tabs are copied, as the store changes below.
    auto target_saved_tabs = target->tabs;
    m_tabs_container->begin_space_change();
    auto direction = static_cast<int>(store.index_of(space_id).value_or(0)) - static_cast<int>(store.index_of(leaving).value_or(0));

    Vector<QPointer<Tab>> leaving_tabs;
    Vector<QPointer<Tab>> leaving_folder_tabs;
    for (int index = 0; index < m_tabs_container->count(); ++index) {
        auto* tab = m_tabs_container->tab(index);
        if (tab->folder_entry_id().has_value())
            leaving_folder_tabs.append(tab);
        else
            leaving_tabs.append(tab);
    }
    if (is_private() == WebView::IsPrivate::No)
        store.set_saved_tabs(leaving, saved_space_tabs(leaving_tabs));

    m_current_space_id = space_id;
    if (is_private() == WebView::IsPrivate::No)
        store.set_current_space_id(space_id);

    // The target's tabs come in before the others leave, so the strip is never empty.
    Tab* tab_to_select = nullptr;
    auto choose = [&](Tab& tab) {
        if (!tab_to_select || (tab_to_select->is_pinned() && !tab.is_pinned()))
            tab_to_select = &tab;
    };
    auto parked = m_space_parked_tabs.take(space_id).value_or({});
    for (auto& tab : parked) {
        if (!tab)
            continue;
        restore_parked_tab(*tab);
        choose(*tab);
    }
    if (!tab_to_select) {
        auto has_essentials_folder = target->essentials_folder_id.has_value();
        for (auto const& saved : target_saved_tabs) {
            // The essentials come back from their folder, below.
            if (saved.pinned && has_essentials_folder)
                continue;
            auto& tab = create_deferred_tab(saved.url, TabLocation::end());
            if (saved.pinned) {
                pin_tab(tab);
                if (saved.pinned_url.has_value())
                    tab.set_pinned_url(saved.pinned_url);
            }
            choose(tab);
        }
    }
    if (!tab_to_select)
        tab_to_select = &create_new_tab(Web::HTML::ActivateTab::Yes, TabLocation::end());
    m_tabs_container->set_current_tab(tab_to_select);

    // NB: The essentials of the space being left go with its other tabs, and those of the target come in.
    m_essentials_are_ready = true;

    Vector<QPointer<Tab>> parked_now;
    for (auto& tab : leaving_tabs) {
        if (tab && park_tab(*tab))
            parked_now.append(tab);
    }
    m_space_parked_tabs.set(leaving, AK::move(parked_now));
    for (auto& tab : leaving_folder_tabs) {
        if (tab)
            park_tab(*tab);
    }

    spaces_changed();
    m_tabs_container->animate_space_change(direction);
}

void BrowserWindow::switch_to_adjacent_space(int direction)
{
    auto const& spaces = Application::space_store().spaces();
    if (spaces.size() < 2)
        return;
    auto index = Application::space_store().index_of(current_space_id()).value_or(0);
    auto next = (static_cast<int>(index) + direction + static_cast<int>(spaces.size())) % static_cast<int>(spaces.size());
    switch_to_space(spaces[next].id);
}

static String space_icon_for(QString const& name)
{
    auto trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return "?"_string;
    // NB: The first character can be an emoji, which takes two UTF-16 units.
    auto first = trimmed.at(0).isHighSurrogate() && trimmed.size() > 1 ? trimmed.left(2) : trimmed.left(1).toUpper();
    return ak_string_from_qstring(first);
}

static Vector<QColor> space_colors_of(Space const& space)
{
    Vector<QColor> colors;
    for (auto const& hex : space.colors) {
        auto color = SpaceTheme::color_from_hex(qstring_from_ak_string(hex));
        if (color.isValid())
            colors.append(color);
    }
    return colors;
}

static Vector<String> space_color_hexes(Vector<QColor> const& colors)
{
    Vector<String> hexes;
    for (auto const& color : colors)
        hexes.append(ak_string_from_qstring(SpaceTheme::hex_from_color(color)));
    return hexes;
}

// FlameBird: a new space asks for its name, its icon and its theme at once.
void BrowserWindow::create_space()
{
    SpaceEditor editor(this, SpaceEditor::Mode::Create, {}, {}, {});
    if (editor.exec() != QDialog::Accepted || editor.name().isEmpty())
        return;

    auto ak_name = ak_string_from_qstring(editor.name());
    auto icon = editor.icon().isEmpty() ? space_icon_for(editor.name()) : ak_string_from_qstring(editor.icon());
    auto folder_id = Application::bookmark_store().add_folder(ak_name);
    auto id = Application::space_store().add_space(ak_name, AK::move(icon), folder_id);
    Application::space_store().set_colors(id, space_color_hexes(editor.colors()));
    Application::the().spaces_changed();
    switch_to_space(id);
    if (editor.wants_custom_colors())
        choose_space_colors(id);
}

void BrowserWindow::edit_space(String const& space_id)
{
    auto space = Application::space_store().find(space_id);
    if (!space.has_value())
        return;
    auto folder_id = space->folder_id;
    SpaceEditor editor(this, SpaceEditor::Mode::Edit, qstring_from_ak_string(space->name), qstring_from_ak_string(space->icon), space_colors_of(*space));
    if (editor.exec() != QDialog::Accepted || editor.name().isEmpty())
        return;

    auto name = ak_string_from_qstring(editor.name());
    auto icon = editor.icon().isEmpty() ? space_icon_for(editor.name()) : ak_string_from_qstring(editor.icon());
    Application::space_store().rename_space(space_id, name, AK::move(icon));
    Application::space_store().set_colors(space_id, space_color_hexes(editor.colors()));
    if (folder_id.has_value() && Application::bookmark_store().find_item_by_id(*folder_id).has_value())
        Application::bookmark_store().edit_folder(*folder_id, name);
    Application::the().spaces_changed();
    if (editor.wants_custom_colors())
        choose_space_colors(space_id);
}

void BrowserWindow::fill_space_menu(QMenu& menu)
{
    menu.clear();
    QPointer<BrowserWindow> window_pointer = this;
    auto current_id = current_space_id();
    auto text = Theme::chrome_palette(*this).color(QPalette::ButtonText);
    for (auto const& space : Application::space_store().spaces()) {
        auto* action = menu.addAction(space_icon(space, text, 16, devicePixelRatioF()), qstring_from_ak_string(space.name), [window_pointer, id = space.id] {
            if (window_pointer)
                window_pointer->switch_to_space(id);
        });
        action->setCheckable(true);
        action->setChecked(space.id == current_id);
    }
    menu.addSeparator();
    menu.addAction("New Space…", [window_pointer] {
        if (window_pointer)
            window_pointer->create_space();
    });
    menu.addAction("Edit Space…", [window_pointer, current_id] {
        if (window_pointer)
            window_pointer->edit_space(current_id);
    });
    menu.addAction("Theme Colors…", [window_pointer, current_id] {
        if (window_pointer)
            window_pointer->choose_space_colors(current_id);
    });
}

void BrowserWindow::rename_space(String const& space_id)
{
    edit_space(space_id);
}

void BrowserWindow::set_space_icon(String const& space_id, String icon)
{
    auto space = Application::space_store().find(space_id);
    if (!space.has_value())
        return;
    auto name = space->name;
    Application::space_store().rename_space(space_id, AK::move(name), AK::move(icon));
    Application::the().spaces_changed();
}

void BrowserWindow::choose_space_icon(String const& space_id)
{
    edit_space(space_id);
}

void BrowserWindow::set_space_colors(String const& space_id, Vector<String> colors)
{
    Application::space_store().set_colors(space_id, AK::move(colors));
    Application::the().spaces_changed();
}

void BrowserWindow::choose_space_colors(String const& space_id)
{
    auto space = Application::space_store().find(space_id);
    if (!space.has_value())
        return;

    auto original_colors = space->colors;
    Vector<QColor> colors;
    for (auto const& hex : original_colors) {
        auto color = SpaceTheme::color_from_hex(qstring_from_ak_string(hex));
        if (color.isValid())
            colors.append(color);
    }

    // FlameBird: the picker floats by the pointer, which has just chosen it from a menu, and applies each change live.
    auto* picker = new SpaceColorPicker(this, qstring_from_ak_string(space->name), AK::move(colors));
    picker->setAttribute(Qt::WA_DeleteOnClose);
    picker->update_chrome_style(Theme::chrome_palette(*this));
    picker->on_change = [this, space_id](Vector<QColor> const& colors) {
        Vector<String> hexes;
        for (auto const& color : colors)
            hexes.append(ak_string_from_qstring(SpaceTheme::hex_from_color(color)));
        set_space_colors(space_id, AK::move(hexes));
    };
    picker->on_cancel = [this, space_id, original_colors = AK::move(original_colors)]() mutable {
        set_space_colors(space_id, original_colors);
    };
    picker->card().layout()->activate();
    picker->adjustSize();
    auto cursor = QCursor::pos();
    auto available = screen() ? screen()->availableGeometry() : QRect(cursor, picker->size());
    auto top_left = cursor - QPoint(picker->width() / 2, 12);
    top_left.setX(clamp(top_left.x(), available.left(), max(available.left(), available.right() - picker->width())));
    top_left.setY(clamp(top_left.y(), available.top(), max(available.top(), available.bottom() - picker->height())));
    picker->set_anchor_point(cursor);
    picker->move(top_left);
    picker->show();
    picker->setFocus();
}

void BrowserWindow::delete_space(String const& space_id)
{
    auto& store = Application::space_store();
    auto space = store.find(space_id);
    if (!space.has_value() || store.spaces().size() <= 1)
        return;

    auto answer = QMessageBox::question(this, "Delete space",
        qformatted("Delete the space \"{}\" and close its tabs? Its bookmark folder is kept.", space->name));
    if (answer != QMessageBox::Yes)
        return;

    if (current_space_id() == space_id)
        switch_to_adjacent_space(1);

    for (auto& tab : m_space_parked_tabs.take(space_id).value_or({})) {
        if (tab)
            tab->deleteLater();
    }
    store.remove_space(space_id);
    Application::the().spaces_changed();
}

Optional<String> BrowserWindow::essentials_folder_id()
{
    auto& space_store = Application::space_store();
    auto& bookmark_store = Application::bookmark_store();
    auto space = space_store.find(current_space_id());
    if (!space.has_value())
        return {};
    if (space->essentials_folder_id.has_value()) {
        if (auto folder = bookmark_store.find_item_by_id(*space->essentials_folder_id); folder.has_value() && folder->is_folder())
            return space->essentials_folder_id;
    }

    // The first space keeps its essentials in a folder at the top of the bookmarks, and the others in their own folder.
    auto space_id = space->id;
    Optional<String> parent_id;
    if (space->folder_id.has_value() && bookmark_store.find_item_by_id(*space->folder_id).has_value())
        parent_id = space->folder_id;
    auto was_syncing = m_is_syncing_essentials;
    m_is_syncing_essentials = true;
    auto folder_id = bookmark_store.add_folder("Essentials"_string, parent_id.has_value() ? Optional<String const&> { *parent_id } : Optional<String const&> {});
    m_is_syncing_essentials = was_syncing;
    space_store.set_essentials_folder_id(space_id, folder_id);
    Application::the().spaces_changed();
    return folder_id;
}

void BrowserWindow::sync_essentials()
{
    if (m_is_syncing_essentials || !m_essentials_are_ready || is_private() == WebView::IsPrivate::Yes || m_is_popup_window == IsPopupWindow::Yes)
        return;
    m_is_syncing_essentials = true;
    ScopeGuard done = [this] { m_is_syncing_essentials = false; };

    auto folder_id = essentials_folder_id();
    if (!folder_id.has_value())
        return;
    auto& store = Application::bookmark_store();
    auto folder = store.find_item_by_id(*folder_id);
    if (!folder.has_value() || !folder->is_folder())
        return;

    struct Essential {
        String id;
        URL::URL url;
        Optional<String> title;
    };
    Vector<Essential> essentials;
    for (auto const& child : folder->folder().children) {
        if (child.is_bookmark())
            essentials.append({ child.id, child.bookmark().url, child.bookmark().title });
    }
    auto find_essential = [&](StringView id) {
        return essentials.find_if([&](auto const& essential) { return essential.id == id; }) != essentials.end();
    };

    Vector<QPointer<Tab>> pinned_tabs;
    for (int index = 0; index < m_tabs_container->count(); ++index) {
        if (auto* tab = m_tabs_container->tab(index); tab && tab->is_pinned())
            pinned_tabs.append(tab);
    }

    // A pinned tab whose bookmark was removed is no longer an essential.
    HashTable<String> linked;
    for (auto& tab : pinned_tabs) {
        if (!tab || !tab->essential_id().has_value())
            continue;
        if (find_essential(*tab->essential_id())) {
            linked.set(*tab->essential_id());
            continue;
        }
        tab->set_essential_id({});
        unpin_tab(*tab);
    }

    // A pinned tab without a bookmark, as one restored from an earlier session, takes the bookmark of its page, or a
    // new one. One whose page is already another essential's is a duplicate, and closes.
    Vector<QPointer<Tab>> duplicates;
    for (auto& tab : pinned_tabs) {
        if (!tab || !tab->is_pinned() || tab->essential_id().has_value())
            continue;
        auto page = tab->pinned_url().value_or(tab->url());
        auto match = essentials.find_if([&](auto const& essential) { return essential.url.equals(page, URL::ExcludeFragment::Yes); });
        if (match != essentials.end() && !linked.contains(match->id)) {
            tab->set_essential_id(match->id);
            linked.set(match->id);
            continue;
        }
        if (match != essentials.end()) {
            duplicates.append(tab);
            continue;
        }
        auto title = tab->title().isEmpty() ? Optional<String> {} : Optional<String> { ak_string_from_qstring(tab->title()) };
        auto id = store.add_bookmark(page, AK::move(title), {}, *folder_id);
        tab->set_essential_id(id);
        linked.set(id);
    }
    for (auto& tab : duplicates) {
        if (tab && m_tabs_container->count() > 1) {
            if (auto index = tab_index(tab); index >= 0)
                close_tab_without_keeping_it(index);
        }
    }

    // A bookmark that was added to the folder, or whose tab is gone, gets a pinned tab, which loads once selected.
    for (auto const& essential : essentials) {
        if (linked.contains(essential.id))
            continue;
        auto& tab = create_deferred_tab(essential.url, TabLocation::end());
        tab.set_essential_id(essential.id);
        pin_tab(tab);
    }
    m_tabs_container->tab_bar()->update();
}

void BrowserWindow::spaces_changed()
{
    auto& store = Application::space_store();
    auto space = store.find(current_space_id());
    auto folder_id = space.has_value() ? space->folder_id : Optional<String> {};
    if (folder_id.has_value() && !Application::bookmark_store().find_item_by_id(*folder_id).has_value())
        folder_id = {};
    m_tabs_container->sidebar_bookmarks_bar().set_root_folder(folder_id, store.space_folder_ids());
    m_tabs_container->bookmarks_bar().set_root_folder(folder_id, store.space_folder_ids());
    m_tabs_container->tab_bar()->sidebar_folders().set_root_folder(folder_id, store.space_folder_ids());
    m_tabs_container->update_space_switcher();

    // NB: This first runs once the window's restored tabs are in, which the essentials are matched to.
    m_essentials_are_ready = true;
    sync_essentials();
}

void BrowserWindow::folder_entries_changed()
{
    m_tabs_container->sidebar_bookmarks_bar().refresh_folder_entries();
    m_tabs_container->tab_bar()->sidebar_folders().update();
}

bool BrowserWindow::show_command_bar(Tab& tab, bool opens_new_tab)
{
    if (m_is_popup_window == IsPopupWindow::Yes || tab_index(&tab) < 0 || !tab.is_loaded())
        return false;
    if (!m_command_bar)
        m_command_bar = new CommandBar(*this, *m_tabs_container);
    m_command_bar->open(tab, opens_new_tab ? CommandBar::OpensNewTab::Yes : CommandBar::OpensNewTab::No);
    return true;
}

void BrowserWindow::show_sidebar_context_menu(QPoint global_position)
{
    auto& store = Application::space_store();
    auto current_space = current_space_id();

    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction("New Tab", this, [this] { open_new_tab(); });
    menu->addAction("New Folder…", this, [this] {
        bool accepted = false;
        auto title = QInputDialog::getText(this, "New folder", "Folder name:", QLineEdit::Normal, {}, &accepted).trimmed();
        if (!accepted || title.isEmpty())
            return;
        auto const& root_folder_id = m_tabs_container->tab_bar()->sidebar_folders().root_folder_id();
        Application::bookmark_store().add_folder(ak_string_from_qstring(title), root_folder_id.has_value() ? Optional<String const&> { *root_folder_id } : Optional<String const&> {});
    });
    menu->addSeparator();

    if (is_private() == WebView::IsPrivate::No) {
        auto* spaces_menu = menu->addMenu("Spaces");
        for (auto const& space : store.spaces()) {
            auto label = space.icon.is_empty() ? qstring_from_ak_string(space.name) : qformatted("{}  {}", space.icon, space.name);
            auto* action = spaces_menu->addAction(label, this, [this, id = space.id] { switch_to_space(id); });
            action->setCheckable(true);
            action->setChecked(space.id == current_space);
        }
        menu->addAction("New Space…", this, [this] { create_space(); });
        menu->addAction("Rename Space…", this, [this, current_space] { rename_space(current_space); });
        menu->addAction("Theme Colors…", this, [this, current_space] { choose_space_colors(current_space); });
        auto* delete_action = menu->addAction("Delete Space…", this, [this, current_space] { delete_space(current_space); });
        delete_action->setEnabled(store.spaces().size() > 1);
        menu->addSeparator();
    }

    m_reopen_closed_tab_action->setEnabled(session().has_closed_units());
    m_always_on_top_action->setChecked(windowFlags().testFlag(Qt::WindowStaysOnTopHint));
    auto current_tab_layout = to_underlying(tab_layout_choice(Application::settings().tab_settings()));
    for (auto* action : m_tab_layout_actions->actions())
        action->setChecked(action->data().toInt() == current_tab_layout);
    menu->addAction("Customize Sidebar…", this, [this] { show_customize_sidebar(); });
    menu->addSeparator();
    menu->addActions(m_window_context_menu->actions());

    menu->popup(global_position);
}

BrowserWindow& BrowserWindow::detach_tab_to_new_window(int index, QPoint global_position, DetachedWindowFollowsPointer follows_pointer)
{
    VERIFY(index >= 0 && index < m_tabs_container->count());

    // NB: A window that follows the pointer can't be maximized, so it takes the size this window has when restored.
    auto size = follows_pointer == DetachedWindowFollowsPointer::Yes && isMaximized() ? normalGeometry().size() : this->size();
    WindowConfiguration configuration {
        .x = Web::DevicePixels { global_position.x() - 160 },
        .y = Web::DevicePixels { global_position.y() - 18 },
        .width = Web::DevicePixels { size.width() },
        .height = Web::DevicePixels { size.height() },
        .maximized = follows_pointer == DetachedWindowFollowsPointer::No && isMaximized(),
    };

    auto& window = Application::the().new_window({}, configuration, IsPopupWindow::No, m_is_private, {}, ShowWindow::No);
    move_tab_to_window(index, window, 0);

    if (configuration.maximized == true)
        window.showMaximized();
    else
        window.show();

    window.activateWindow();
    window.raise();
    return window;
}

void BrowserWindow::set_failed_download_count(size_t count)
{
    // Failed downloads that are cleared or retried are no longer looked at.
    m_failed_download_count = count;
    m_acknowledged_failed_download_count = min(m_acknowledged_failed_download_count, count);
}

void BrowserWindow::acknowledge_failed_downloads()
{
    m_acknowledged_failed_download_count = m_failed_download_count;
    toolbar().update_downloads_button();
}

void BrowserWindow::set_current_tab(Tab* tab)
{
    if (tab == m_current_tab)
        return;

    // A tab that waits to load, such as a restored tab, loads once it's selected.
    if (tab) {
        tab->ensure_loaded();
        Application::background_tab_loader().did_select_tab(*tab);
    }

    // What a tab's toolbar showed belongs to that tab, so it goes away with it however another tab is selected.
    if (m_current_tab) {
        m_current_tab->close_popovers();
        m_current_tab->view().set_system_visibility_state(Web::HTML::VisibilityState::Hidden);
        m_current_tab->view().set_current_tab_of_window(false);
    }

    // A tab filed in a sidebar folder goes back into its folder once another tab is selected.
    if (auto* previous = m_current_tab; previous && previous != tab && previous->folder_entry_id().has_value()) {
        QTimer::singleShot(0, this, [this, previous = QPointer<Tab> { previous }] {
            if (previous && previous != m_current_tab && previous->folder_entry_id().has_value())
                park_folder_tab(*previous);
        });
    }

    m_current_tab = tab;
    m_background_tabs_from_current_tab.clear();

    if (m_current_tab) {
        m_current_tab->clear_attention();
        m_current_tab->view().set_system_visibility_state(Web::HTML::VisibilityState::Visible);
        m_current_tab->view().set_current_tab_of_window(true);

        if (auto session_tab_id = m_current_tab->session_tab_id(); session_tab_id.has_value())
            session().active_tab_changed(*session_tab_id);
    }

    update_pointer_lock_toast();
    reposition_page_cards();
    Application::the().report_active_view();
    // FlameBird: a folder's open bookmark is drawn selected while its tab is.
    m_tabs_container->tab_bar()->sidebar_folders().update();
    update_popup_bar();
}

void BrowserWindow::show_page_card(PageCardSlot slot, QString const& title, QString const& text, Vector<PageCard::Button> buttons)
{
    auto& card = m_page_cards[to_underlying(slot)];
    if (card)
        card->deleteLater();
    card = new PageCard(*m_tabs_container, title, text, AK::move(buttons));
    QObject::connect(card, &QObject::destroyed, this, [this] {
        QTimer::singleShot(0, this, [this] { reposition_page_cards(); });
    });
    if (m_page_cards_view)
        m_page_cards_view->add_floating_surface(*card, WebContentView::FloatingSurfaceStay::UntilDismissed);
    card->show();
    // The shadow of a card follows where the card moves while it is shown, so the card only moves once it is.
    reposition_page_cards();
}

// The cards stack from the top of the page down, in the order of their slots.
void BrowserWindow::reposition_page_cards()
{
    static constexpr int CARD_SPACING = 10;

    // The cards float over the page of the current tab alone.
    auto* view = m_current_tab ? &m_current_tab->view() : nullptr;
    if (m_page_cards_view != view) {
        // NB: The toast floats over the page of the current tab too, so that the page surface steps aside for it.
        if (m_page_cards_view)
            m_page_cards_view->remove_floating_surface(*m_toast);
        if (view)
            view->add_floating_surface(*m_toast);
        for (auto& card : m_page_cards) {
            if (card && m_page_cards_view)
                m_page_cards_view->remove_floating_surface(*card);
            if (card && view)
                view->add_floating_surface(*card, WebContentView::FloatingSurfaceStay::UntilDismissed);
        }
        m_page_cards_view = view;
    }

    int top_offset = 0;
    for (auto& card : m_page_cards) {
        if (!card || !view)
            continue;
        card->reposition(*view, top_offset);
        top_offset += card->height() + CARD_SPACING;
    }
}

void BrowserWindow::activate_tab(int index)
{
    m_tabs_container->set_current_index(index);
}

Tab* BrowserWindow::activate_tab_with_url(URL::URL const& url, URL::ExcludeFragment exclude_fragment)
{
    for (int index = 0; index < m_tabs_container->count(); ++index) {
        auto* tab = m_tabs_container->tab(index);
        if (tab && tab->url().equals(url, exclude_fragment)) {
            m_tabs_container->set_current_index(index);
            return tab;
        }
    }
    return nullptr;
}

bool BrowserWindow::definitely_close_tab(int index)
{
    return close_tab(index, SessionStore::KeepForReopening::Yes);
}

void BrowserWindow::close_tab_without_keeping_it(int index)
{
    (void)close_tab(index, SessionStore::KeepForReopening::No);
}

bool BrowserWindow::close_tab(int index, SessionStore::KeepForReopening keep_for_reopening)
{
    cancel_window_close_preflight();

    if (m_tabs_container->count() == 1 && RemoteDownloads::the().has_active_downloads() && visible_browser_window_count() <= 1) {
        QPointer<Tab> tab_to_close = m_tabs_container->tab(index);
        if (!Application::the().confirm_stop_active_downloads(this))
            return false;

        index = tab_index(tab_to_close);
        if (index < 0)
            return false;
    }

    auto* tab = m_tabs_container->tab(index);
    m_tabs_container->remove_tab(index);
    if (auto session_tab_id = tab->session_tab_id(); session_tab_id.has_value()) {
        SessionStore::TabClosed closed {
            .tab_id = *session_tab_id,
            .closed_at = UnixDateTime::now(),
            .keep_for_reopening = keep_for_reopening,
        };
        if (auto result = session().tab_closed(AK::move(closed)); result.is_error())
            dbgln("Unable to record the closed tab in the session store: {}", result.error());
        // NB: The view may still report its history until it's deleted, and reopening the tab reuses its id.
        tab->clear_session_tab_id();
    }
    Application::the().update_reopen_recently_closed_actions();
    tab->deleteLater();

    if (m_tabs_container->count() == 0)
        close();

    return true;
}

// A discarded tab stands in the tab strip as one that a restored session hasn't loaded yet, which it is replaced with.
// Closing the tab's view closes its pages, and so lets the processes that hosted them exit if they host nothing else.
void BrowserWindow::discard_tab(Tab& tab, bool allow_pinned)
{
    // NB: The Hub decides which tabs to discard. The user may have selected or pinned the tab while the request was on
    //     its way, or its window may have stopped keeping its history, which the Hub learns of soon after. A tab that
    //     reviews a report would lose the report, which only its page holds, and one with an unfinished edit of its
    //     address would lose the edit.
    auto index = tab_index(&tab);
    if (index < 0 || &tab == m_current_tab || (!allow_pinned && tab.is_pinned()) || tab.is_in_report_review() || tab.location_edit_with_parked_editing()) {
        tab.view().decline_discard();
        return;
    }
    if (!tab.is_loaded() || !tab.session_tab_id().has_value()) {
        dbgln("Unable to discard tab {}", tab.url());
        if (tab.is_loaded())
            tab.view().decline_discard();
        return;
    }

    // NB: The Hub has the final say, as the tab may have started to do something the user would miss since it asked.
    auto discarded_tab_state_id = tab.view().keep_state_for_discarding();
    if (!discarded_tab_state_id.has_value())
        return;

    DeferredTab deferred_tab {
        .session_tab_id = *tab.session_tab_id(),
        .url = tab.url(),
        .title = tab.title(),
        .favicon = tab.favicon(),
        .history = tab.view().session_history_snapshot(),
        .discarded_tab_state_id = discarded_tab_state_id,
        .first_load = {},
    };
    auto* discarded_tab = new Tab(this, AK::move(deferred_tab));
    discarded_tab->set_pinned(tab.is_pinned());
    discarded_tab->set_pinned_url(tab.pinned_url());
    discarded_tab->set_needs_attention(tab.needs_attention());
    // NB: The tab that stands in for the discarded one takes its place among the tabs that the window and other tabs
    //     refer to, such as the background tabs opened from the current tab, which new ones open after.
    for (auto& background_tab : m_background_tabs_from_current_tab) {
        if (background_tab == &tab)
            background_tab = discarded_tab;
    }
    for (int i = 0; i < m_tabs_container->count(); ++i) {
        if (auto* other_tab = m_tabs_container->tab(i))
            other_tab->did_replace_tab(tab, *discarded_tab);
    }

    uninitialize_tab(&tab);
    m_tabs_container->replace_tab(index, discarded_tab);
    initialize_tab(discarded_tab);
    tab_title_changed(index, discarded_tab->title());
    tab_favicon_changed(index, discarded_tab->favicon());
    tab.deleteLater();
}

// The current tab is unloaded once another tab is selected, which must not be one the process also hosts, as the tab
// would keep the process.
// NB: An unloaded tab is never selected for this, as nothing tells which process it would load into.
static Optional<int> tab_to_select_when_unloading(BrowserWindow& window, int index, Vector<u64> const& other_view_ids)
{
    auto is_hosted_elsewhere = [&](int candidate) {
        auto* tab = window.tab_at(candidate);
        return tab->is_loaded() && !other_view_ids.contains_slow(tab->view().view_id());
    };
    for (int distance = 1; distance < window.tab_count(); ++distance) {
        if (index + distance < window.tab_count() && is_hosted_elsewhere(index + distance))
            return index + distance;
        if (index - distance >= 0 && is_hosted_elsewhere(index - distance))
            return index - distance;
    }
    return {};
}

// A tab the process also hosts may be in any window, and is unloaded along with the tab the user picked.
static bool other_tab_may_be_unloaded(u64 view_id)
{
    auto* view = RemoteView::find(view_id);
    if (!view)
        return false;
    for (auto* widget : QApplication::topLevelWidgets()) {
        auto* window = as_if<BrowserWindow>(widget);
        if (!window)
            continue;
        if (auto* tab = window->tab_for_view(*view))
            return tab != window->current_tab() && tab->may_be_discarded();
    }
    return false;
}

Optional<Vector<u64>> BrowserWindow::other_tabs_to_unload_with(Tab& tab)
{
    auto index = tab_index(&tab);
    if (index < 0 || !tab.may_be_discarded())
        return {};
    auto other_view_ids = tab.view().other_tabs_to_unload_with();
    if (!other_view_ids.has_value())
        return {};
    // NB: The Hub doesn't know which tabs the UI keeps, so a peer that declines its discard would keep the process.
    for (auto view_id : *other_view_ids) {
        if (!other_tab_may_be_unloaded(view_id))
            return {};
    }
    if (&tab == m_current_tab && !tab_to_select_when_unloading(*this, index, *other_view_ids).has_value())
        return {};
    return other_view_ids;
}

// The user may unload a tab, and the other tabs of its process with it, to let the process exit. The Hub then discards
// them like the tabs it discards itself.
void BrowserWindow::unload_tab(Tab& tab)
{
    auto other_view_ids = other_tabs_to_unload_with(tab);
    if (!other_view_ids.has_value())
        return;
    if (&tab == m_current_tab)
        activate_tab(*tab_to_select_when_unloading(*this, tab_index(&tab), *other_view_ids));
    tab.view().unload_by_user();
}

void BrowserWindow::move_tab(int old_index, int new_index)
{
    auto* tab = m_tabs_container->tab(old_index);
    if (!tab)
        return;

    auto pinned_count = pinned_tab_count();
    if (tab->is_pinned())
        new_index = clamp(new_index, 0, pinned_count - 1);
    else
        new_index = clamp(new_index, pinned_count, m_tabs_container->count() - 1);
    if (new_index != old_index)
        m_tabs_container->tab_bar()->moveTab(old_index, new_index);
}

int BrowserWindow::pinned_tab_count() const
{
    return m_tabs_container->tab_bar()->pinned_tab_count();
}

int BrowserWindow::constrain_insertion_index(int index, bool pinned) const
{
    auto pinned_count = pinned_tab_count();
    if (pinned)
        return clamp(index, 0, pinned_count);
    // FlameBird: a sidebar folder's open tab stays at the end of the strip, where it is left out of the list.
    auto end = m_tabs_container->count();
    while (end > pinned_count && m_tabs_container->tab(end - 1)->folder_entry_id().has_value())
        --end;
    return clamp(index, pinned_count, end);
}

void BrowserWindow::pin_tab(Tab& tab, Optional<int> pinned_index)
{
    auto index = tab_index(&tab);
    if (index < 0 || tab.is_pinned())
        return;

    auto pinned_count = pinned_tab_count();
    auto destination = clamp(pinned_index.value_or(pinned_count), 0, pinned_count);
    tab.set_pinned(true);
    // FlameBird: the essential remembers the page it was pinned with, as a bookmark in its space's essentials folder.
    if (!m_is_syncing_essentials && is_private() == WebView::IsPrivate::No && !tab.essential_id().has_value()) {
        if (auto folder_id = essentials_folder_id(); folder_id.has_value()) {
            m_is_syncing_essentials = true;
            auto title = tab.title().isEmpty() ? Optional<String> {} : Optional<String> { ak_string_from_qstring(tab.title()) };
            auto favicon_hash = tab.is_loaded() ? tab.view().favicon_hash() : Optional<String> {};
            tab.set_essential_id(Application::bookmark_store().add_bookmark(tab.url(), AK::move(title), AK::move(favicon_hash), *folder_id));
            m_is_syncing_essentials = false;
        }
    }
    tab.set_pinned_url(tab.url());
    if (index != destination)
        m_tabs_container->tab_bar()->moveTab(index, destination);
    pinned_state_changed(tab);
}

void BrowserWindow::unpin_tab(Tab& tab)
{
    auto index = tab_index(&tab);
    if (index < 0 || !tab.is_pinned())
        return;

    auto destination = pinned_tab_count() - 1;
    // FlameBird: an essential that is unpinned leaves its space's essentials, and its bookmark goes with it.
    if (auto essential_id = tab.essential_id(); essential_id.has_value()) {
        tab.set_essential_id({});
        if (!m_is_syncing_essentials && Application::bookmark_store().find_item_by_id(*essential_id).has_value()) {
            m_is_syncing_essentials = true;
            Application::bookmark_store().remove_item(*essential_id);
            m_is_syncing_essentials = false;
        }
    }
    tab.set_pinned_url({});
    tab.set_pinned(false);
    if (index != destination)
        m_tabs_container->tab_bar()->moveTab(index, destination);
    pinned_state_changed(tab);
}

void BrowserWindow::pinned_state_changed(Tab& tab)
{
    // A move already reported the new order, through the tab bar's tabMoved signal.
    if (auto session_tab_id = tab.session_tab_id(); session_tab_id.has_value()) {
        if (auto result = session().tab_pinned_changed(*session_tab_id, tab.is_pinned()); result.is_error())
            dbgln("Unable to record the tab's pin in the session store: {}", result.error());
    }
    update_tab_close_button(tab);
    m_tabs_container->update_tab_layout();
}

void BrowserWindow::activate_first_unpinned_tab()
{
    if (auto first_unpinned = pinned_tab_count(); first_unpinned < m_tabs_container->count())
        activate_tab(first_unpinned);
}

void BrowserWindow::register_window_with_session_store()
{
    if (auto session_window_id = session().window_opened(); session_window_id.is_error())
        dbgln("Unable to register the new window with the session store: {}", session_window_id.error());
    else
        m_session_window_id = session_window_id.value();
}

void BrowserWindow::sync_session_tab_order()
{
    if (!m_session_window_id.has_value())
        return;

    Vector<SessionTabId> tab_order;
    tab_order.ensure_capacity(m_tabs_container->count());
    for (int i = 0; i < m_tabs_container->count(); ++i) {
        if (auto session_tab_id = m_tabs_container->tab(i)->session_tab_id(); session_tab_id.has_value())
            tab_order.append(*session_tab_id);
    }

    SessionStore::TabOrderChanged changed {
        .window_id = *m_session_window_id,
        .ordered_tabs = AK::move(tab_order),
    };
    session().tab_order_changed(AK::move(changed));
}

void BrowserWindow::open_file()
{
    m_current_tab->open_file();
}

void BrowserWindow::request_to_close_tab(int index)
{
    auto* tab = m_tabs_container->tab(index);
    tab->request_close();
}

int BrowserWindow::tab_index(Tab* tab)
{
    return m_tabs_container->index_of(tab);
}

void BrowserWindow::update_window_title(QString const& title)
{
    char const* format = is_private() == WebView::IsPrivate::Yes
        ? "%1 - " BROWSER_PRODUCT_NAME " (Private)"
        : "%1 - " BROWSER_PRODUCT_NAME;
    setWindowTitle(QString(format).arg(title));
}

void BrowserWindow::tab_title_changed(int index, QString const& title)
{
    m_tabs_container->set_tab_text(index, title);
    m_tabs_container->set_tab_tooltip(index, title);

    if (m_tabs_container->current_index() == index) {
        update_window_title(title);
        update_popup_bar();
    }
}

void BrowserWindow::tab_favicon_changed(int index, QIcon const& icon)
{
    if (index < 0)
        return;
    m_tabs_container->set_tab_icon(index, icon);
}

void BrowserWindow::update_chrome_style()
{
    menuBar()->setStyleSheet(ChromeStyle::menu_bar_style_sheet(Theme::chrome_palette(*this)));
    if (m_ladybird_menu_zoom_row)
        m_ladybird_menu_zoom_row->update_style();
    if (m_popup_bar) {
        auto const& chrome = Theme::chrome(*this);
        auto const& panel = Theme::panel();
        m_popup_bar->setStyleSheet(QStringLiteral("#FlameBirdPopupBar { background: %1; border-bottom: 1px solid %2; }")
                .arg(chrome.toolbar.name(QColor::HexArgb), chrome.divider.name(QColor::HexArgb)));
        m_popup_title->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(panel.text.name()));
        m_popup_domain->setStyleSheet(QStringLiteral("color: %1;").arg(panel.muted.name()));
        auto button_style = QStringLiteral("QPushButton { border: 1px solid %1; border-radius: 6px; padding: 3px 10px; background: %2; color: %3; }"
                                           " QPushButton:hover { background: %4; }")
                                .arg(chrome.divider.name(QColor::HexArgb), panel.control.name(QColor::HexArgb), panel.text.name(), chrome.hover.name(QColor::HexArgb));
        m_popup_copy_button->setStyleSheet(button_style);
        m_popup_open_tab_button->setStyleSheet(button_style);
    }
}

void BrowserWindow::initialize_popup_bar(QVBoxLayout& main_layout)
{
    m_popup_bar = new QWidget(this);
    m_popup_bar->setObjectName("FlameBirdPopupBar");
    m_popup_bar->setFixedHeight(38);
    auto* layout = new QHBoxLayout(m_popup_bar);
    layout->setContentsMargins(12, 4, 12, 4);
    layout->setSpacing(8);

    m_popup_title = new QLabel(m_popup_bar);
    m_popup_title->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    m_popup_title->setMaximumWidth(280);

    m_popup_domain = new QLabel(m_popup_bar);
    m_popup_domain->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_popup_domain->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    m_popup_copy_button = new QPushButton("Copy Link", m_popup_bar);
    m_popup_copy_button->setFocusPolicy(Qt::NoFocus);
    m_popup_copy_button->setCursor(Qt::PointingHandCursor);
    QObject::connect(m_popup_copy_button, &QPushButton::clicked, this, [this] {
        auto* tab = current_tab();
        if (!tab || !tab->is_loaded())
            return;
        if (auto* clipboard = QApplication::clipboard())
            clipboard->setText(qstring_from_ak_string(tab->view().url().serialize()));
        m_popup_copy_button->setText("Copied");
        QTimer::singleShot(1500, this, [this] {
            if (m_popup_copy_button)
                m_popup_copy_button->setText("Copy Link");
        });
    });

    m_popup_open_tab_button = new QPushButton("Open as Tab", m_popup_bar);
    m_popup_open_tab_button->setFocusPolicy(Qt::NoFocus);
    m_popup_open_tab_button->setCursor(Qt::PointingHandCursor);
    QObject::connect(m_popup_open_tab_button, &QPushButton::clicked, this, &BrowserWindow::open_popup_as_tab);

    layout->addWidget(m_popup_title);
    layout->addWidget(m_popup_domain, 1);
    layout->addWidget(m_popup_copy_button);
    layout->addWidget(m_popup_open_tab_button);

    main_layout.addWidget(m_popup_bar);
    update_popup_bar();
}

void BrowserWindow::update_popup_bar()
{
    if (!m_popup_bar)
        return;
    auto* tab = current_tab();
    if (!tab)
        return;
    auto title = tab->title().isEmpty() ? QStringLiteral("Popup") : tab->title();
    m_popup_title->setText(m_popup_title->fontMetrics().elidedText(title, Qt::ElideRight, m_popup_title->maximumWidth()));
    if (tab->is_loaded()) {
        auto url = tab->view().url();
        auto host = url.host().has_value() ? qstring_from_ak_string(url.serialized_host()) : qstring_from_ak_string(url.serialize());
        m_popup_domain->setText(host);
        m_popup_domain->setToolTip(qstring_from_ak_string(url.serialize()));
    }
}

void BrowserWindow::open_popup_as_tab()
{
    auto index = m_tabs_container->current_index();
    if (index < 0)
        return;

    BrowserWindow* target = nullptr;
    for (auto* widget : QApplication::topLevelWidgets()) {
        auto* window = qobject_cast<BrowserWindow*>(widget);
        if (window && window != this && window->is_popup_window() == IsPopupWindow::No && window->is_private() == m_is_private) {
            target = window;
            break;
        }
    }

    if (!target) {
        WindowConfiguration configuration {
            .x = Web::DevicePixels { pos().x() },
            .y = Web::DevicePixels { pos().y() },
            .width = Web::DevicePixels { max(width(), 1000) },
            .height = Web::DevicePixels { max(height(), 720) },
        };
        target = &Application::the().new_window({}, configuration, IsPopupWindow::No, m_is_private, {}, ShowWindow::No);
    }

    move_tab_to_window(index, *target, target->tab_count());
    target->show();
    target->activateWindow();
    target->raise();
    close();
}

void BrowserWindow::initialize_tab_buttons(Tab* tab)
{
    auto index = m_tabs_container->index_of(tab);
    m_tabs_container->set_tab_icon(index, tab->tab_icon());

    // A pinned tab has no close button.
    m_tabs_container->tab_bar()->set_tab_close_button(index, tab->is_pinned() ? nullptr : create_tab_close_button(*tab));
    m_tabs_container->update_tab_button_visibility();
    update_tab_audio_button(*tab);
}

TabBarButton* BrowserWindow::create_tab_close_button(Tab& tab)
{
    auto* close_button = new TabBarButton(create_chrome_icon(ChromeIcon::TabClose, Theme::chrome_palette(*this)), TabBarButton::Role::Close);
    close_button->setToolTip("Close Tab");
    connect(close_button, &QPushButton::clicked, this, [this, tab = &tab]() {
        m_tabs_container->tab_bar()->lock_tab_widths();
        request_to_close_tab(m_tabs_container->index_of(tab));
    });
    return close_button;
}

void BrowserWindow::update_tab_close_button(Tab& tab)
{
    auto index = m_tabs_container->index_of(&tab);
    if (index < 0)
        return;

    m_tabs_container->tab_bar()->set_tab_close_button(index, tab.is_pinned() ? nullptr : create_tab_close_button(tab));
    m_tabs_container->update_tab_button_visibility();
}

void BrowserWindow::update_tab_button_icons()
{
    for (int index = 0; index < m_tabs_container->count(); ++index) {
        if (auto* button = m_tabs_container->tab_bar()->tab_close_button(index))
            button->setIcon(create_chrome_icon(ChromeIcon::TabClose, Theme::chrome_palette(*this)));

        if (auto* button = m_tabs_container->tab_bar()->tab_audio_button(index))
            button->setIcon(icon_for_page_mute_state(*m_tabs_container->tab(index)));
    }
}

void BrowserWindow::create_menu_bar_window_controls()
{
    if constexpr (!use_native_macos_window_controls()) {
        auto window_control_buttons = create_window_control_buttons(*menuBar(), "LadybirdMenuBarWindowControls", { 16, 16 }, { 34, 30 });
        m_menu_bar_window_controls = window_control_buttons.container;
        m_menu_bar_minimize_window_button = window_control_buttons.minimize;
        m_menu_bar_maximize_window_button = window_control_buttons.maximize;
        m_menu_bar_close_window_button = window_control_buttons.close;
        auto on_left = window_controls_on_left();
        if (!on_left)
            menuBar()->setCornerWidget(m_menu_bar_window_controls, Qt::TopRightCorner);

        // NB: A menu bar insets its corner widgets by its leading padding, so the room before the first menu comes from
        //     a corner widget of its own, and the window controls can reach the window's edge.
        auto* leading_room = new QWidget(menuBar());
        auto* leading_room_layout = new QHBoxLayout(leading_room);
        leading_room_layout->setContentsMargins(on_left ? 0 : MENU_BAR_LEADING_ROOM, 0, 0, 0);
        if (on_left) {
            leading_room_layout->setSpacing(0);
            leading_room_layout->addWidget(m_menu_bar_window_controls);
            leading_room_layout->addSpacing(MENU_BAR_LEADING_ROOM);
        }
        menuBar()->setCornerWidget(leading_room, Qt::TopLeftCorner);

        connect(m_menu_bar_minimize_window_button, &QToolButton::clicked, this, [this] {
            showMinimized();
        });
        connect(m_menu_bar_maximize_window_button, &QToolButton::clicked, this, [this] {
            toggle_window_maximized();
        });
        connect(m_menu_bar_close_window_button, &QToolButton::clicked, this, [this] {
            close();
        });

        update_menu_bar_window_control_icons();
    }
}

void BrowserWindow::handle_menu_bar_event(QWidget& widget, QEvent& event)
{
    switch (event.type()) {
    case QEvent::ShortcutOverride:
    case QEvent::KeyPress: {
        // WebContentView sends unhandled keys to its parent after the page has seen them.
        if (!event.spontaneous())
            break;

        auto const& key_event = static_cast<QKeyEvent const&>(event);
        if (key_event.key() != Qt::Key_Alt) {
            // A shortcut can consume the key press, so cancel the Alt tap on ShortcutOverride as well.
            m_alt_key_pressed_alone = false;
        } else if (event.type() == QEvent::KeyPress && !key_event.isAutoRepeat()) {
            m_alt_key_pressed_alone = key_event.modifiers() == Qt::AltModifier && !QApplication::activePopupWidget();
        }

        break;
    }

    case QEvent::KeyRelease: {
        if (!event.spontaneous())
            break;

        auto const& key_event = static_cast<QKeyEvent const&>(event);
        if (key_event.key() != Qt::Key_Alt || key_event.isAutoRepeat() || !exchange(m_alt_key_pressed_alone, false))
            break;
        if (key_event.modifiers() != Qt::NoModifier)
            break;

        if (m_menu_bar_temporarily_visible) {
            QTimer::singleShot(0, this, &BrowserWindow::hide_temporary_menu_bar);
        } else if (menuBar()->isHidden()) {
            // Qt has already chosen the recipient of this release. Focus the bar before it routes the next key.
            reveal_menu_bar_temporarily();
        }

        break;
    }

    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
        m_alt_key_pressed_alone = false;
        if (m_menu_bar_temporarily_visible && &widget != menuBar() && !menuBar()->isAncestorOf(&widget))
            QTimer::singleShot(0, this, &BrowserWindow::hide_temporary_menu_bar);
        break;

    case QEvent::FocusOut:
        if (m_menu_bar_temporarily_visible && &widget == menuBar() && static_cast<QFocusEvent const&>(event).reason() != Qt::PopupFocusReason)
            QTimer::singleShot(0, this, &BrowserWindow::hide_temporary_menu_bar);
        break;

    default:
        break;
    }
}

void BrowserWindow::reveal_menu_bar_temporarily()
{
    if (!isActiveWindow() || isFullScreen() || page_is_fullscreen() || QApplication::activePopupWidget() || !menuBar()->isHidden() || menuBar()->isNativeMenuBar())
        return;

    m_focus_before_menu_bar = focusWidget();
    m_menu_bar_temporarily_visible = true;
    update_menu_bar_visibility();

    // Qt only tracks Alt while the menu bar is visible. Replay the events it uses to enter keyboard navigation.
    QKeyEvent shortcut_override(QEvent::ShortcutOverride, Qt::Key_Alt, Qt::NoModifier);
    QApplication::sendEvent(this, &shortcut_override);
    QKeyEvent key_release(QEvent::KeyRelease, Qt::Key_Alt, Qt::AltModifier);
    QApplication::sendEvent(this, &key_release);
}

void BrowserWindow::hide_temporary_menu_bar()
{
    if (!exchange(m_menu_bar_temporarily_visible, false))
        return;

    if (auto previous_focus = exchange(m_focus_before_menu_bar, {}); previous_focus && previous_focus->window() == this && focusWidget() == menuBar())
        previous_focus->setFocus(Qt::MenuBarFocusReason);

    update_menu_bar_visibility();
}

void BrowserWindow::update_menu_bar_visibility()
{
    auto show_menu_bar = show_menu_bar_option_available() && !page_is_fullscreen()
        && (Application::settings().appearance().show_menu_bar || m_menu_bar_temporarily_visible);

    // Update the controls first so the menu bar measures its corner widgets with the controls visible when shown.
    if (m_menu_bar_window_controls)
        m_menu_bar_window_controls->setVisible(show_menu_bar && uses_client_side_decorations());

    menuBar()->setVisible(show_menu_bar);

    // A full-screen window has no window controls of its own on display, so the chrome leaves no room for them.
    m_tabs_container->set_window_controls_visible(!show_menu_bar && has_chrome_in_titlebar() && !isFullScreen() && !page_is_fullscreen());
}

bool BrowserWindow::page_is_fullscreen() const
{
    return m_fullscreen_mode && m_fullscreen_mode->is_api_fullscreen();
}

void BrowserWindow::update_menu_bar_window_control_icons()
{
    if (!m_menu_bar_minimize_window_button || !m_menu_bar_maximize_window_button || !m_menu_bar_close_window_button)
        return;

    auto is_maximized = this->isMaximized();
    m_menu_bar_minimize_window_button->setIcon(create_chrome_icon(ChromeIcon::WindowMinimize, Theme::chrome_palette(*this)));
    m_menu_bar_maximize_window_button->setIcon(create_chrome_icon(is_maximized ? ChromeIcon::WindowRestore : ChromeIcon::WindowMaximize, Theme::chrome_palette(*this)));
    m_menu_bar_maximize_window_button->setToolTip(is_maximized ? "Restore" : "Maximize");
    m_menu_bar_close_window_button->setIcon(create_chrome_icon(ChromeIcon::WindowClose, Theme::chrome_palette(*this)));
}

void BrowserWindow::window_control_buttons_changed()
{
    // A menu bar measures its corner widgets only when they are set, shown or hidden.
    if (m_menu_bar_window_controls) {
        for (auto corner : { Qt::TopLeftCorner, Qt::TopRightCorner })
            menuBar()->setCornerWidget(menuBar()->cornerWidget(corner), corner);
    }
    m_tabs_container->window_control_buttons_changed();
}

void BrowserWindow::update_window_decoration_state()
{
    clear_resize_cursor();

    auto should_be_frameless = uses_client_side_decorations();
    auto is_frameless = windowFlags().testFlag(Qt::FramelessWindowHint);

    if (is_frameless != should_be_frameless) {
        auto was_visible = isVisible();
        auto was_fullscreen = isFullScreen();
        auto was_maximized = isMaximized();

        set_client_side_decoration_flags(should_be_frameless);

        if (was_visible) {
            if (was_fullscreen)
                showFullScreen();
            else if (was_maximized)
                showMaximized();
            else
                show();
        }
    }

    update_menu_bar_visibility();
    update_window_border();
}

void BrowserWindow::toggle_window_maximized()
{
    if (isMaximized())
        showNormal();
    else
        showMaximized();
    update_menu_bar_window_control_icons();
}

bool BrowserWindow::start_window_move()
{
    auto* handle = windowHandle();
    if (!handle)
        return false;
#if defined(AK_OS_MACOS)
    if (start_appkit_window_drag(*this))
        return true;
#endif
    return handle->startSystemMove();
}

void BrowserWindow::set_always_on_top(bool always_on_top)
{
    auto flags = windowFlags();
    flags.setFlag(Qt::WindowStaysOnTopHint, always_on_top);

    // NB: setWindowFlags() hides the window, so update the flags of the existing native window instead.
    overrideWindowFlags(flags);
    if (auto* handle = windowHandle())
        handle->setFlags(flags);
#if defined(AK_OS_WINDOWS)
    // Qt gives the native window the styles of the flags, which leave out the frame's.
    give_frameless_window_native_frame_styles();
#endif
}

void BrowserWindow::tab_audio_state_changed(int index)
{
    if (index < 0)
        return;
    update_tab_audio_button(*m_tabs_container->tab(index));
    update_media_center();
}

void BrowserWindow::update_media_center()
{
    m_tabs_container->update_media_center();
}

// The tab is shown playing audio, muted or not, while the view shows it playing audio. A muted tab keeps its button, as
// that is the only way to unmute it.
void BrowserWindow::update_tab_audio_button(Tab& tab)
{
    auto index = tab_index(&tab);
    auto* tab_bar = m_tabs_container->tab_bar();
    auto shows_playing_audio = tab.is_loaded() && tab.view().tab_indicator_visible(WebView::TabIndicator::PlayingAudio);

    auto* button = tab_bar->tab_audio_button(index);
    if (!tab.is_loaded() || (!shows_playing_audio && tab.view().page_mute_state() == Web::HTML::MuteState::Unmuted)) {
        if (button) {
            tab_bar->set_tab_audio_button(index, nullptr);
            m_tabs_container->update_tab_button_visibility();
        }
        return;
    }

    if (!button) {
        button = new TabBarButton(icon_for_page_mute_state(tab), TabBarButton::Role::Audio);
        button->setObjectName("LadybirdAudioState");
        connect(button, &QPushButton::clicked, this, [&tab]() {
            tab.view().toggle_page_mute_state();
        });
        tab_bar->set_tab_audio_button(index, button);
        m_tabs_container->update_tab_button_visibility();
    }
    button->setIcon(icon_for_page_mute_state(tab));
    button->setToolTip(tool_tip_for_page_mute_state(tab));
}

QIcon BrowserWindow::icon_for_page_mute_state(Tab& tab) const
{
    switch (tab.view().page_mute_state()) {
    case Web::HTML::MuteState::Muted:
        return create_chrome_icon(ChromeIcon::VolumeMuted, Theme::chrome_palette(*this));
    case Web::HTML::MuteState::Unmuted:
        return create_chrome_icon(ChromeIcon::Volume, Theme::chrome_palette(*this));
    }

    VERIFY_NOT_REACHED();
}

QString BrowserWindow::tool_tip_for_page_mute_state(Tab& tab) const
{
    switch (tab.view().page_mute_state()) {
    case Web::HTML::MuteState::Muted:
        return "Unmute tab";
    case Web::HTML::MuteState::Unmuted:
        return "Mute tab";
    }

    VERIFY_NOT_REACHED();
}

void BrowserWindow::show_all_tabs()
{
    m_tabs_container->show_all_tabs();
}

void BrowserWindow::move_focus_between_chrome_and_page()
{
    if (!m_current_tab)
        return;
    if (m_current_tab->view().hasFocus())
        m_current_tab->focus_location_editor();
    else
        m_current_tab->view().setFocus(Qt::ShortcutFocusReason);
}

void BrowserWindow::open_next_tab()
{
    if (m_tabs_container->count() <= 1)
        return;

    auto next_index = m_tabs_container->current_index() + 1;
    if (next_index >= m_tabs_container->count())
        next_index = 0;
    m_tabs_container->set_current_index(next_index);
}

void BrowserWindow::open_previous_tab()
{
    if (m_tabs_container->count() <= 1)
        return;

    auto next_index = m_tabs_container->current_index() - 1;
    if (next_index < 0)
        next_index = m_tabs_container->count() - 1;
    m_tabs_container->set_current_index(next_index);
}

void BrowserWindow::show_find_in_page()
{
    if (!m_current_tab)
        return;

    m_current_tab->show_find_in_page();
}

void BrowserWindow::set_window_rect(Optional<Web::DevicePixels> x, Optional<Web::DevicePixels> y, Optional<Web::DevicePixels> width, Optional<Web::DevicePixels> height)
{
    x = x.value_or(0);
    y = y.value_or(0);
    if (!width.has_value() || width.value() == 0)
        width = 800;
    if (!height.has_value() || height.value() == 0)
        height = 600;

    setGeometry(x.value().value(), y.value().value(), width.value().value(), height.value().value());
}

QRect BrowserWindow::rect_fitted_into(QRect rect, QRect const& bounds)
{
    rect.setSize(rect.size().boundedTo(bounds.size()));
    rect.moveLeft(clamp(rect.left(), bounds.left(), bounds.right() - rect.width() + 1));
    rect.moveTop(clamp(rect.top(), bounds.top(), bounds.bottom() - rect.height() + 1));
    return rect;
}

void BrowserWindow::place_popup_window(Web::HTML::WebViewHints const& hints, QScreen const& opener_screen)
{
    // NB: The window must be shown, as Qt does not lay out a hidden window, so the size of the tab bar and toolbar is not
    //     known before that.
    VERIFY(isVisible());

    // A page asks for the position of the window's frame, as that is the position it sees.
    auto position = pos();
    if (hints.screen_x.has_value())
        position.setX(hints.screen_x->value());
    if (hints.screen_y.has_value())
        position.setY(hints.screen_y->value());

    // NB: A Wayland compositor decides where a window goes and does not tell where that is. The window is then taken to
    //     be on the screen of the window it was opened from.
    static bool const is_wayland = QGuiApplication::platformName().startsWith(QStringLiteral("wayland"));
    auto const* target_screen = is_wayland ? nullptr : QGuiApplication::screenAt(position);
    if (!target_screen)
        target_screen = &opener_screen;
    auto available_geometry = target_screen->availableGeometry();

    // A page asks for the size of its viewport, so the window is larger than that by the size of what is around the
    // viewport. A size of 0 leaves the size of the window as it is.
    auto size_around_viewport = size() - view().size();
    auto frame_size = frameGeometry().size() - size();
    auto window_size = size();
    if (hints.width.has_value() && hints.width->value() > 0)
        window_size.setWidth(min(hints.width->value(), available_geometry.width()) + size_around_viewport.width());
    if (hints.height.has_value() && hints.height->value() > 0)
        window_size.setHeight(min(hints.height->value(), available_geometry.height()) + size_around_viewport.height());
    resize(window_size.boundedTo(available_geometry.size() - frame_size));

    move(rect_fitted_into({ position, frameGeometry().size() }, available_geometry).topLeft());
}

void BrowserWindow::enter_fullscreen()
{
    m_tabs_container->set_tab_bar_visible(false);
    if (m_popup_bar)
        m_popup_bar->hide();
    update_menu_bar_visibility();

    // The window comes back in the state it had: A window the user already made full screen stays so after the page
    // leaves full screen, and a maximized one is maximized again.
    m_window_was_fullscreen_before_page = isFullScreen();
    m_window_was_maximized_before_page = isMaximized();
    setWindowState(windowState() | Qt::WindowFullScreen);

    m_tabs_container->update_bookmarks_bar_visibility();
}

void BrowserWindow::exit_fullscreen()
{
    if (!current_tab())
        return;

    if (m_is_popup_window == IsPopupWindow::Yes) {
        if (m_popup_bar)
            m_popup_bar->show();
    } else {
        m_tabs_container->set_tab_bar_visible(true);
    }
    update_menu_bar_visibility();

    // A full-screen window is no longer maximized, so it has to ask to be maximized again. On macOS, the window is
    // zoomed again as it leaves full screen, and asking for the normal state would then unzoom it.
    if (!m_window_was_fullscreen_before_page) {
        auto state = windowState() & ~Qt::WindowFullScreen;
        if (m_window_was_maximized_before_page)
            state |= Qt::WindowMaximized;
        setWindowState(state);
    }

    m_tabs_container->update_bookmarks_bar_visibility();
}

bool BrowserWindow::event(QEvent* event)
{
#if defined(AK_OS_WINDOWS)
    if (event->type() == QEvent::WinIdChange)
        give_frameless_window_native_frame_styles();
#endif
#if defined(AK_OS_MACOS)
    // NB: Qt sends the show event before the native window appears, so it never shows with its controls unmoved.
    if (event->type() == QEvent::Show) {
        hide_appkit_window_title(*this);
        offset_appkit_window_controls(*this, NATIVE_WINDOW_CONTROL_X_OFFSET, NATIVE_WINDOW_CONTROL_Y_OFFSET);
    }
    // NB: Qt sends this right after it sets the native title, which also puts the controls back in their default place.
    if (event->type() == QEvent::WindowTitleChange)
        reapply_appkit_window_control_offsets(*this);
    if (event->type() == QEvent::PlatformSurface) {
        auto* platform_surface_event = static_cast<QPlatformSurfaceEvent*>(event);
        if (platform_surface_event->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated) {
            QTimer::singleShot(0, this, [this] {
                hide_appkit_window_title(*this);
                offset_appkit_window_controls(*this, NATIVE_WINDOW_CONTROL_X_OFFSET, NATIVE_WINDOW_CONTROL_Y_OFFSET);
            });
        }
    }
#endif

    if (event->type() == QEvent::WindowActivate) {
        Application::the().set_active_window(*this);
        Application::the().report_active_view();
        // A quit raises and closes windows in its own order, so the restore order keeps how they were used before it.
        if (!Application::the().is_quit_in_progress())
            report_activation_to_session_store();
        QTimer::singleShot(0, this, [this] {
            refresh_resize_cursor_at_current_position(true);
        });
        QTimer::singleShot(50, this, [this] {
            refresh_resize_cursor_at_current_position(true);
        });
    } else if (event->type() == QEvent::WindowDeactivate || event->type() == QEvent::Hide) {
        clear_resize_cursor();
        m_alt_key_pressed_alone = false;
        hide_temporary_menu_bar();
    }

    return QMainWindow::event(event);
}

bool BrowserWindow::eventFilter(QObject* object, QEvent* event)
{
    auto* widget = as_if<QWidget>(object);
    if (!widget || widget->window() != this)
        return QMainWindow::eventFilter(object, event);
    if constexpr (show_menu_bar_option_available())
        handle_menu_bar_event(*widget, *event);
    if (!has_chrome_in_titlebar())
        return QMainWindow::eventFilter(object, event);

    // A double click whose first click landed on another widget, such as the sidebar's toggle, which then moved away
    // from under the pointer, is no double click on what is under the pointer now. On the empty chrome, it does not
    // toggle whether the window is maximized. Other widgets still get it, as it is their only event for that click.
    // NB: Widgets get the second click of a double click only as a double click, not as a press. An event that a
    //     widget ignores goes on to its parent, and is seen here again with the same timestamp. Only the widget it
    //     first went to counts.
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick) {
        auto* mouse_event = static_cast<QMouseEvent*>(event);
        if (mouse_event->button() == Qt::LeftButton) {
            if (event->type() == QEvent::MouseButtonPress && mouse_event->timestamp() != m_last_left_press_timestamp) {
                m_last_left_press_widget = widget;
                m_last_left_press_timestamp = mouse_event->timestamp();
            } else if (event->type() == QEvent::MouseButtonDblClick && mouse_event->timestamp() != m_last_double_click_timestamp) {
                m_last_double_click_timestamp = mouse_event->timestamp();
                m_double_click_started_elsewhere = m_last_left_press_widget != widget;
                m_last_left_press_widget = widget;
                m_last_left_press_timestamp = mouse_event->timestamp();
            }
        }
    }

    if (event->type() == QEvent::ContextMenu) {
        if (widget->contextMenuPolicy() == Qt::PreventContextMenu)
            return QMainWindow::eventFilter(object, event);

        auto* context_menu_event = static_cast<QContextMenuEvent*>(event);
        auto position = context_menu_event->pos();
        auto is_empty_menu_bar_area = widget == menuBar() && menuBar()->actionAt(position) == nullptr;
        if (!is_empty_window_drag_region(*widget, position) && !is_empty_menu_bar_area)
            return QMainWindow::eventFilter(object, event);

        show_window_context_menu(context_menu_event->globalPos());
        return true;
    }

    auto is_button = qobject_cast<QAbstractButton*>(object) != nullptr;

    // The window controls run to the window's edge. While the window can be resized, that edge still resizes it.
    if (is_button && uses_client_side_decorations() && !isMaximized() && !isFullScreen()) {
        auto is_press = event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick;
        auto is_mouse_event = is_press || event->type() == QEvent::MouseMove;
        auto position = is_mouse_event ? widget->mapTo(this, static_cast<QMouseEvent*>(event)->position().toPoint()) : mapFromGlobal(QCursor::pos());
        if (auto edges = resize_edges_for_position(position); edges & (Qt::LeftEdge | Qt::RightEdge)) {
            // NB: Even if the resize does not start, a press here must not reach the button and close the window.
            if (is_press) {
                auto* handle = windowHandle();
                if (handle && event->type() == QEvent::MouseButtonPress && static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton)
                    handle->startSystemResize(edges);
                return true;
            }
            is_button = false;
        }
    }

    if (is_button && (event->type() == QEvent::Enter || event->type() == QEvent::MouseMove || event->type() == QEvent::Leave)) {
        clear_resize_cursor();
    } else if (event->type() == QEvent::Enter) {
        update_resize_cursor(mapFromGlobal(QCursor::pos()));
    } else if (event->type() == QEvent::MouseMove) {
        auto* mouse_event = static_cast<QMouseEvent*>(event);
        update_resize_cursor(widget->mapTo(this, mouse_event->position().toPoint()));
    } else if (event->type() == QEvent::Leave) {
        auto position = mapFromGlobal(QCursor::pos());
        if (rect().contains(position))
            update_resize_cursor(position);
        else
            clear_resize_cursor();
    } else if (event->type() != QEvent::MouseButtonPress && event->type() != QEvent::MouseButtonDblClick) {
        return QMainWindow::eventFilter(object, event);
    }

    if (event->type() != QEvent::MouseButtonPress && event->type() != QEvent::MouseButtonDblClick)
        return QMainWindow::eventFilter(object, event);

    if (is_button)
        return QMainWindow::eventFilter(object, event);

    auto* mouse_event = static_cast<QMouseEvent*>(event);
    if (mouse_event->button() != Qt::LeftButton)
        return QMainWindow::eventFilter(object, event);

    auto position = widget->mapTo(this, mouse_event->position().toPoint());
    auto edges = uses_client_side_decorations() ? resize_edges_for_position(position) : Qt::Edges {};
    if (event->type() == QEvent::MouseButtonPress && !isMaximized() && !isFullScreen()) {
        if (edges != Qt::Edges {}) {
            auto* handle = windowHandle();
            if (handle && handle->startSystemResize(edges))
                return true;
        }
    }

    if (is_empty_window_drag_region(*widget, mouse_event->position().toPoint()) && !isFullScreen()) {
        if (event->type() == QEvent::MouseButtonDblClick) {
            if (!m_double_click_started_elsewhere)
                toggle_window_maximized();
            return true;
        }

        if (start_window_move())
            return true;
    }

    if (isFullScreen() || widget != menuBar() || menuBar()->actionAt(mouse_event->position().toPoint()) != nullptr)
        return QMainWindow::eventFilter(object, event);

    if (event->type() == QEvent::MouseButtonDblClick) {
        if (!m_double_click_started_elsewhere)
            toggle_window_maximized();
        return true;
    }

    if (start_window_move())
        return true;

    return QMainWindow::eventFilter(object, event);
}

Qt::Edges BrowserWindow::resize_edges_for_position(QPoint const& position) const
{
    Qt::Edges edges;
    auto in_left_resize_edge = position.x() <= WINDOW_RESIZE_BORDER_WIDTH;
    auto in_right_resize_edge = position.x() >= width() - WINDOW_RESIZE_BORDER_WIDTH;
    auto in_top_resize_edge = position.y() <= WINDOW_RESIZE_BORDER_WIDTH;
    auto in_bottom_resize_edge = position.y() >= height() - WINDOW_RESIZE_BORDER_WIDTH;
    auto in_left_resize_corner = position.x() <= WINDOW_RESIZE_CORNER_WIDTH;
    auto in_right_resize_corner = position.x() >= width() - WINDOW_RESIZE_CORNER_WIDTH;
    auto in_top_resize_corner = position.y() <= WINDOW_RESIZE_CORNER_WIDTH;
    auto in_bottom_resize_corner = position.y() >= height() - WINDOW_RESIZE_CORNER_WIDTH;

    if (in_left_resize_edge || (in_left_resize_corner && (in_top_resize_corner || in_bottom_resize_corner)))
        edges |= Qt::LeftEdge;
    if (in_right_resize_edge || (in_right_resize_corner && (in_top_resize_corner || in_bottom_resize_corner)))
        edges |= Qt::RightEdge;
    if (in_top_resize_edge || (in_top_resize_corner && (in_left_resize_corner || in_right_resize_corner)))
        edges |= Qt::TopEdge;
    if (in_bottom_resize_edge || (in_bottom_resize_corner && (in_left_resize_corner || in_right_resize_corner)))
        edges |= Qt::BottomEdge;

    return edges;
}

Optional<Qt::CursorShape> BrowserWindow::resize_cursor_for_edges(Qt::Edges edges) const
{
    if (edges == Qt::Edges {})
        return {};

    if ((edges & Qt::TopEdge && edges & Qt::LeftEdge) || (edges & Qt::BottomEdge && edges & Qt::RightEdge))
        return Qt::SizeFDiagCursor;
    if ((edges & Qt::TopEdge && edges & Qt::RightEdge) || (edges & Qt::BottomEdge && edges & Qt::LeftEdge))
        return Qt::SizeBDiagCursor;
    if (edges & Qt::LeftEdge || edges & Qt::RightEdge)
        return Qt::SizeHorCursor;
    if (edges & Qt::TopEdge || edges & Qt::BottomEdge)
        return Qt::SizeVerCursor;

    return {};
}

void BrowserWindow::update_resize_cursor(QPoint const& position)
{
    if (!uses_client_side_decorations() || isMaximized() || isFullScreen() || !rect().contains(position)) {
        clear_resize_cursor();
        return;
    }

    auto cursor_shape = resize_cursor_for_edges(resize_edges_for_position(position));
    if (!cursor_shape.has_value()) {
        clear_resize_cursor();
        return;
    }

    if (m_resize_cursor_active)
        QApplication::changeOverrideCursor(*cursor_shape);
    else {
        QApplication::setOverrideCursor(*cursor_shape);
        m_resize_cursor_active = true;
    }
}

void BrowserWindow::refresh_resize_cursor_at_current_position(bool force_reapply)
{
    auto position = mapFromGlobal(QCursor::pos());
    auto* child = childAt(position);
    for (auto* object = child; object; object = qobject_cast<QWidget*>(object->parent())) {
        if (qobject_cast<QAbstractButton*>(object)) {
            clear_resize_cursor();
            return;
        }
    }

    if (force_reapply && m_resize_cursor_active) {
        QApplication::restoreOverrideCursor();
        m_resize_cursor_active = false;
    }

    update_resize_cursor(position);
}

void BrowserWindow::clear_resize_cursor()
{
    if (!m_resize_cursor_active)
        return;

    QApplication::restoreOverrideCursor();
    m_resize_cursor_active = false;
}

void BrowserWindow::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    update_window_border();

    for_each_tab([&](auto& tab) {
        tab.view().set_window_size({ width(), height() });
    });

    report_session_window_geometry();
}

void BrowserWindow::changeEvent(QEvent* event)
{
    // NB: The chrome's colors follow the color scheme as well as the palette, and a color scheme change can leave the
    //     palette as it was, so that only a ThemeChange arrives.
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange || event->type() == QEvent::ThemeChange) {
        update_chrome_style();
        update_menu_bar_window_control_icons();
        update_tab_button_icons();
    } else if (event->type() == QEvent::WindowStateChange) {
        if (isFullScreen()) {
            m_alt_key_pressed_alone = false;
            hide_temporary_menu_bar();
        }
        update_menu_bar_visibility();
        update_menu_bar_window_control_icons();
        m_tabs_container->update_window_button_icons();
        update_window_border();
        report_session_window_geometry();

        QWindowStateChangeEvent* stateChangeEvent = static_cast<QWindowStateChangeEvent*>(event);
        bool was_fullscreen = stateChangeEvent->oldState() & Qt::WindowFullScreen;
        bool is_fullscreen = windowState() & Qt::WindowFullScreen;

        if (is_fullscreen && !was_fullscreen) {
            m_fullscreen_mode->entered_fullscreen();
        } else if (!is_fullscreen && was_fullscreen) {
            // NB: A window that leaves full screen without the page asking, such as from the window's own controls,
            //     takes the page out of full screen too.
            m_fullscreen_mode->exit(FullscreenMode::ExitInitiatedBy::UI);
        }
    }
    QWidget::changeEvent(event);
}

void BrowserWindow::appearance_changed()
{
    auto const& appearance = Application::settings().appearance();
    SystemAppearance::the().apply_interface_theme(appearance.interface_theme);
    SystemAppearance::the().apply_color_theme(appearance.color_theme);

    update_menu_bar_visibility();
    m_tabs_container->update_toolbar_button_visibility();
    m_tabs_container->update_bookmarks_bar_visibility();

    for_each_tab([](Tab& tab) {
        tab.view().update_palette();
    });
}

void BrowserWindow::new_tab_page_url_changed()
{
    if (Application::settings().appearance().show_bookmarks_bar == WebView::ShowBookmarksBar::OnNewTabPage)
        m_tabs_container->update_bookmarks_bar_visibility();
}

void BrowserWindow::config_variable_changed(WebView::ConfigVariableID variable)
{
    if (variable == WebView::ConfigVariableID::UseClientSideWindowDecorations)
        update_window_decoration_state();
}

void BrowserWindow::set_client_side_decoration_flags(bool enabled)
{
    setWindowFlag(Qt::FramelessWindowHint, enabled);
#if defined(AK_OS_WINDOWS)
    give_frameless_window_native_frame_styles();
#endif
}

#if defined(AK_OS_WINDOWS)
// Windows gives a window with the styles of a resizable frame its shadow and its rounded corners. Qt leaves those
// styles off a frameless window, but answers for it that the whole window is its client area, so that there is no
// frame to see: the window keeps Qt's geometry, and the chrome still finds the edges to resize the window by itself.
void BrowserWindow::give_frameless_window_native_frame_styles()
{
    if (!windowFlags().testFlag(Qt::FramelessWindowHint) || internalWinId() == 0)
        return;
    auto window = reinterpret_cast<HWND>(internalWinId());
    static constexpr LONG_PTR frame_styles = WS_THICKFRAME | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    auto style = GetWindowLongPtrW(window, GWL_STYLE);
    if ((style & frame_styles) != frame_styles) {
        SetWindowLongPtrW(window, GWL_STYLE, style | frame_styles);
        SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
    // A window that started out as a popup is not rounded unless it asks to be.
    DWM_WINDOW_CORNER_PREFERENCE corner_preference = DWMWCP_ROUND;
    DwmSetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &corner_preference, sizeof(corner_preference));
}

// A maximized window with the styles of a resizable frame hangs past the edges of the work area by as much as the frame
// would be thick. With no frame there to hide, the contents stay inside the work area. A full screen window covers the
// whole screen instead, though it stays maximized as well.
QMargins BrowserWindow::maximized_window_overhang() const
{
    if (!windowFlags().testFlag(Qt::FramelessWindowHint) || !isMaximized() || isFullScreen() || internalWinId() == 0)
        return {};
    auto window = reinterpret_cast<HWND>(internalWinId());
    RECT window_rect {};
    MONITORINFO monitor_info {};
    monitor_info.cbSize = sizeof(monitor_info);
    if (!GetWindowRect(window, &window_rect) || !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor_info))
        return {};
    auto const& work_area = monitor_info.rcWork;
    auto to_logical = [&](LONG overhang) { return qCeil(max<LONG>(overhang, 0) / devicePixelRatioF()); };
    return QMargins(to_logical(work_area.left - window_rect.left), to_logical(work_area.top - window_rect.top),
        to_logical(window_rect.right - work_area.right), to_logical(window_rect.bottom - work_area.bottom));
}
#endif

bool BrowserWindow::should_draw_window_border() const
{
#if defined(AK_OS_WINDOWS)
    // Windows draws the border of the window itself.
    return false;
#else
    return windowFlags().testFlag(Qt::FramelessWindowHint) && !isFullScreen() && !isMaximized();
#endif
}

void BrowserWindow::update_window_border()
{
#if defined(AK_OS_WINDOWS)
    // A minimized window lies far off the screen, so it would seem to hang far past the work area. It keeps the margins
    // it had.
    if (isMinimized())
        return;
#endif
    auto draw_border = should_draw_window_border();

    // The rectangular contents must fit inside the inner edge of the rounded outline. Child widgets paint after us,
    // and native page surfaces on Wayland are not clipped by the window mask.
    auto contents_inset = draw_border ? qCeil(WINDOW_CORNER_RADIUS - ((WINDOW_CORNER_RADIUS - 1) / AK::sqrt(2.0))) : 0;
    auto contents_margins = QMargins(contents_inset, contents_inset, contents_inset, contents_inset);
#if defined(AK_OS_WINDOWS)
    contents_margins += maximized_window_overhang();
#endif
    setContentsMargins(contents_margins);

    if (draw_border) {
        QPainterPath outline;
        outline.addRoundedRect(QRectF(rect()), WINDOW_CORNER_RADIUS, WINDOW_CORNER_RADIUS);
        setMask(QRegion(outline.toFillPolygon().toPolygon()));
    } else {
        clearMask();
    }

    update();
}

void BrowserWindow::paintEvent(QPaintEvent* event)
{
    QMainWindow::paintEvent(event);

    QPainter painter(this);
    if (!should_draw_window_border()) {
#if !defined(AK_OS_MACOS)
        painter.fillRect(rect(), palette().window());
#endif
        return;
    }

    if (testAttribute(Qt::WA_OpaquePaintEvent))
        painter.fillRect(rect(), palette().window());
    painter.setRenderHint(QPainter::Antialiasing);

    auto color = ChromeStyle::chrome_window_outline(Theme::chrome_palette(*this));
    painter.setPen(QPen(color, 1));
    painter.setBrush(palette().window());
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), WINDOW_CORNER_RADIUS - 0.5, WINDOW_CORNER_RADIUS - 0.5);
}

void BrowserWindow::moveEvent(QMoveEvent* event)
{
    QWidget::moveEvent(event);

    for_each_tab([&](auto& tab) {
        tab.view().set_window_position({ x(), y() });
    });

    report_session_window_geometry();
}

void BrowserWindow::wheelEvent(QWheelEvent* event)
{
    if (!m_current_tab)
        return;

    if (wheel_event_scrolls_continuously(*event))
        return;

    if ((event->modifiers() & Qt::ControlModifier) != 0) {
        if (event->angleDelta().y() > 0)
            m_current_tab->view().zoom_in();
        else if (event->angleDelta().y() < 0)
            m_current_tab->view().zoom_out();
    }
}

void BrowserWindow::closeEvent(QCloseEvent* event)
{
    if (!m_window_close_approved) {
        if (m_window_close_coordinator.is_running()) {
            event->ignore();
            return;
        }

        if (RemoteDownloads::the().has_active_downloads()) {
            if (visible_browser_window_count() <= 1) {
                if (!Application::the().confirm_stop_active_downloads(this)) {
                    event->ignore();
                    return;
                }
            }
        }

        begin_window_close_preflight();
        event->ignore();
        return;
    }

    Vector<Function<void()>> close_requests;
    for_each_tab([&](auto& tab) {
        close_requests.append(tab.prepare_for_window_close());
    });
    for (auto& close_request : close_requests)
        close_request();

    clear_resize_cursor();

    auto active_tab_index = m_window_close_active_tab_index.value_or(static_cast<i64>(max(m_tabs_container->current_index(), 0)));

    if (m_is_private == WebView::IsPrivate::No) {
        if (m_is_popup_window == IsPopupWindow::No) {
            Application::settings().set_window_settings({
                .position = Gfx::IntPoint { pos().x(), pos().y() },
                .size = Gfx::IntSize { width(), height() },
                .maximized = isMaximized(),
            });
        }
    }

    QObject::deleteLater();

    QMainWindow::closeEvent(event);

    if (event->isAccepted() && m_session_window_id.has_value()) {
        SessionStore::WindowClosing closing {
            .window_id = *m_session_window_id,
            .active_tab_index = active_tab_index,
            .closed_at = UnixDateTime::now(),
        };
        if (auto result = session().window_closing(AK::move(closing)); result.is_error())
            dbgln("Unable to record the closing window in the session store: {}", result.error());
        for (int i = 0; i < m_tabs_container->count(); ++i)
            m_tabs_container->tab(i)->clear_session_tab_id();
        Application::the().update_reopen_recently_closed_actions();
    }
}

void BrowserWindow::request_close_preflight(Function<void(bool approved)> on_complete)
{
    if (m_window_close_approved) {
        on_complete(true);
        return;
    }

    // A close the user already started on this window gives way to the caller's check, which asks every page again.
    if (m_window_close_coordinator.is_running())
        cancel_window_close_preflight();

    begin_window_close_preflight(AK::move(on_complete));
}

void BrowserWindow::raise_for_close_prompt()
{
    // Only an application-wide check carries a completion; a close the user started on this window is already in front.
    if (!m_window_close_coordinator.is_running() || !m_window_close_preflight_on_complete)
        return;

    // A page's beforeunload prompt shows inside this window, which may sit behind other windows or in the Dock while a
    // close check asks it, so the window comes to the front first, where the user can see the prompt.
    bring_to_front();
}

void BrowserWindow::bring_to_front()
{
    if (isMinimized())
        setWindowState(windowState() & ~Qt::WindowMinimized);
    raise();
    activateWindow();
}

Tab* BrowserWindow::tab_for_view(RemoteView const& view) const
{
    for (int index = 0; index < m_tabs_container->count(); ++index) {
        // A restored tab that hasn't loaded yet has no view, so it can't be the tab of this one.
        auto* tab = m_tabs_container->tab(index);
        if (tab && tab->is_loaded() && &tab->view() == &view)
            return tab;
    }
    return nullptr;
}

void BrowserWindow::report_activation_to_session_store()
{
    if (m_session_window_id.has_value())
        session().window_activated(*m_session_window_id);
}

void BrowserWindow::report_session_window_geometry()
{
    if (!m_session_window_id.has_value())
        return;

    // Entering full screen clears the maximized state, and the window then fills the screen — so the last report from
    // before it, with its normal rect and maximized flag, stands as the window's saved geometry.
    if (isFullScreen())
        return;

    // A maximized window keeps the geometry it had before, for when it's restored.
    auto rect = isMaximized() ? normalGeometry() : geometry();
    SessionWindowGeometry window_geometry {
        .x = rect.x(),
        .y = rect.y(),
        .width = rect.width(),
        .height = rect.height(),
        .maximized = isMaximized(),
    };
    session().window_geometry_changed(*m_session_window_id, window_geometry);
}

void BrowserWindow::begin_window_close_preflight(Function<void(bool approved)> on_complete)
{
    m_window_close_active_tab_index = static_cast<i64>(max(m_tabs_container->current_index(), 0));
    m_window_close_original_active_tab = m_current_tab;
    m_window_close_current_preflight_tab = nullptr;
    m_window_close_approved_tabs.clear();

    Vector<QPointer<Tab>> tabs;
    if (m_current_tab)
        tabs.append(m_current_tab);
    for_each_tab([&](auto& tab) {
        if (&tab != m_current_tab)
            tabs.append(&tab);
    });

    Vector<WindowCloseCoordinator::Preflight> preflights;
    preflights.ensure_capacity(tabs.size());
    for (auto tab : tabs) {
        preflights.append([this, tab](Function<void(bool)> on_complete) mutable {
            if (!tab) {
                on_complete(true);
                return;
            }

            auto index = tab_index(tab);
            if (index < 0) {
                on_complete(true);
                return;
            }

            // A page only prompts while it's shown, so only tabs whose pages listen for beforeunload are switched to.
            if (tab->is_loaded() && tab->view().needs_beforeunload_check())
                activate_tab(index);
            m_window_close_current_preflight_tab = tab;
            auto weak_this = QPointer<BrowserWindow>(this);
            tab->request_window_close_preflight([weak_this, tab, on_complete = AK::move(on_complete)](bool approved) mutable {
                // NB: The coordinator that would take this answer went away with the window.
                if (!weak_this)
                    return;
                if (weak_this->m_window_close_current_preflight_tab == tab)
                    weak_this->m_window_close_current_preflight_tab = nullptr;
                if (approved && tab && !weak_this->m_window_close_approved_tabs.contains([&](auto const& approved_tab) { return approved_tab == tab; }))
                    weak_this->m_window_close_approved_tabs.append(tab);
                on_complete(approved);
            });
        });
    }

    // With a completion, approval only marks the window as approved (so that a later close() goes straight through),
    // and the caller decides when to close it.
    m_window_close_preflight_on_complete = AK::move(on_complete);

    auto weak_this = QPointer<BrowserWindow>(this);
    m_window_close_coordinator.start(
        AK::move(preflights),
        [weak_this] {
            if (!weak_this)
                return;
            weak_this->m_window_close_approved = true;
            if (auto on_complete = AK::move(weak_this->m_window_close_preflight_on_complete)) {
                // The window stays open until the caller closes it, so it goes back to the tab it showed before the
                // check, which the session store then keeps as its active tab.
                if (auto* original_tab = weak_this->m_window_close_original_active_tab.data()) {
                    auto index = weak_this->tab_index(original_tab);
                    if (index >= 0)
                        weak_this->activate_tab(index);
                }
                on_complete(true);
                return;
            }
            QTimer::singleShot(0, weak_this, [weak_this] {
                if (weak_this && weak_this->m_window_close_approved)
                    weak_this->close();
            });
        },
        [weak_this] {
            if (!weak_this)
                return;
            if (auto* original_tab = weak_this->m_window_close_original_active_tab.data()) {
                auto index = weak_this->tab_index(original_tab);
                if (index >= 0)
                    weak_this->activate_tab(index);
            }
            weak_this->m_window_close_active_tab_index.clear();
            weak_this->m_window_close_original_active_tab = nullptr;
            weak_this->m_window_close_current_preflight_tab = nullptr;
            weak_this->m_window_close_approved_tabs.clear();
            weak_this->for_each_tab([](auto& tab) {
                tab.cancel_window_close_preflight();
            });
            if (auto on_complete = AK::move(weak_this->m_window_close_preflight_on_complete))
                on_complete(false);
        });
}

void BrowserWindow::cancel_window_close_preflight()
{
    if (m_window_close_coordinator.is_running()) {
        m_window_close_coordinator.cancel();
        return;
    }

    if (!m_window_close_approved)
        return;

    if (auto* original_tab = m_window_close_original_active_tab.data()) {
        auto index = tab_index(original_tab);
        if (index >= 0)
            activate_tab(index);
    }
    m_window_close_approved = false;
    m_window_close_active_tab_index.clear();
    m_window_close_original_active_tab = nullptr;
    m_window_close_current_preflight_tab = nullptr;
    m_window_close_approved_tabs.clear();
    for_each_tab([](auto& tab) {
        tab.cancel_window_close_preflight();
    });
}

void BrowserWindow::on_tab_navigated_by_user(Tab& tab)
{
    // The user is moving on from the page that the background tabs were opened from.
    if (&tab == m_current_tab)
        m_background_tabs_from_current_tab.clear();
}

void BrowserWindow::on_tab_load_start(Tab& tab)
{
    if (!m_window_close_coordinator.is_running() && !m_window_close_approved)
        return;

    if (m_window_close_current_preflight_tab == &tab || m_window_close_approved_tabs.contains([&](auto const& approved_tab) { return approved_tab == &tab; }))
        cancel_window_close_preflight();
}

}
