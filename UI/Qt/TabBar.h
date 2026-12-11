/*
 * Copyright (c) 2024-2026, Tim Flynn <trflynn89@ladybird.org>
 * Copyright (c) 2024, Jamie Mansfield <jmansfield@cadixdev.org>
 * Copyright (c) 2024, Sam Atkins <sam@ladybird.org>
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/OwnPtr.h>
#include <AK/Array.h>
#include <AK/Function.h>
#include <AK/HashMap.h>
#include <AK/HashTable.h>
#include <AK/Optional.h>
#include <AK/ScopeGuard.h>
#include <AK/TypeCasts.h>
#include <AK/Vector.h>
#include <AK/kmalloc.h>
#include <LibGfx/Size.h>
#include <LibWebView/BrowsingSession.h>
#include <LibWebView/Settings.h>
#include <UI/Qt/BookmarkStore.h>
#include <UI/Qt/BookmarksBar.h>
#include <UI/Qt/NotificationBar.h>
#include <UI/Qt/PlainText.h>
#include <UI/Qt/Tab.h>
#include <UI/Qt/WindowToolbar.h>

#include <QHash>
#include <QLabel>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QStackedWidget>
#include <QStaticText>
#include <QTabBar>
#include <QWidget>

class QAction;
class QBoxLayout;
class QContextMenuEvent;
class QDragEnterEvent;
class QDragLeaveEvent;
class QDragMoveEvent;
class QDropEvent;
class QEvent;
class QIcon;
class QLabel;
class QMenu;
class QMouseEvent;
class QPaintEvent;
class QResizeEvent;
class QSpacerItem;
class QToolButton;
class QTimer;
class QVariantAnimation;
class QWheelEvent;

namespace Ladybird {

class AllTabsPopover;
class ChromeHeaderButton;
class LadybirdButton;

class TabBarButton;
class TabCaptureIndicator;
class TabWidget;
class WebContentView;
class SidebarFolders;
class SidebarPipFrame;
class MediaCard;
class WindowControlsReveal;

static constexpr int TAB_ICON_SIZE = 16;

// How much further the first and last horizontal tabs reach toward the ends of the strip, to make room for the selected
// tab's foot there.
struct HorizontalTabEndRoom {
    qreal left { 0 };
    qreal right { 0 };
};

enum class TabLayout : u8 {
    Horizontal,
    VerticalCollapsed,
    VerticalExpanded,
};

class TabBar final : public QTabBar {
    Q_OBJECT

    // FlameBird: the essentials' grid and the space's folders (see UI/Qt/FlameBird).
public:
    // How the essentials' grid is laid out (see WebView::TabSettings).
    struct EssentialsLayout {
        int max_columns { 4 };
        bool fill_width { true };
        bool centered { false };
        int tile_height { 31 };
        bool operator==(EssentialsLayout const&) const = default;
    };
    void set_essentials_layout(EssentialsLayout);
    // Whether the space's folders show under the essentials.
    void set_shows_sidebar_folders(bool);
    // The space's bookmark folders sit between the essentials and the tabs, and look like tabs themselves.
    SidebarFolders& sidebar_folders() const { return *m_sidebar_folders; }
    void sidebar_folders_changed();

private:
    EssentialsLayout m_essentials_layout;
    bool m_shows_sidebar_folders { true };
    int sidebar_folders_height() const;
    int hidden_tail_count() const;
    bool has_unpinned_shown_tabs() const { return count() - pinned_tab_count() - hidden_tail_count() > 0; }
    bool is_hidden_tab(int index) const;
    // FlameBird: The tabs of a split show in a box of their own in the expanded sidebar. Only the first of them takes
    // the box's height, with the room around it; the others take none.
    int split_height_of(int index) const;
    int unpinned_height_before(int index) const;
    QRect split_box_rect(int index) const;
    void update_sidebar_folders_geometry();
    SidebarFolders* m_sidebar_folders { nullptr };
    void execute_tab_context_menu(Tab&, QPoint global_position);
    // A tab dragged along the strip can be dropped on a folder of the sidebar, or on either half of the page to split.
    bool drag_over_flamebird_targets(Tab& dragged, QPoint position);
    bool drop_on_flamebird_targets(Tab& dragged, QPoint global_position);
    void end_flamebird_drag_targets();
    // A tab dragged onto a part of a split's box in the sidebar splits that part, as one dragged onto the page does.
    bool update_split_box_drop(Tab& dragged, QPoint position);
    void clear_split_box_drop();
    QRect split_box_drop_highlight() const;
    QPointer<Tab> m_split_box_drop_target;
    u8 m_split_box_drop_edge { 0 };

    // End of FlameBird.

public:
    AK_ALLOC_WITH_KMALLOC;

    explicit TabBar(TabWidget*);

    void set_available_width(int width);

    Optional<ToolTipContent> tooltip_at(QPoint) const;

    TabWidget* tab_widget() const { return m_tab_widget; }
    TabLayout tab_layout() const { return m_tab_layout; }
    void set_tab_layout(TabLayout);
    // While collapsed vertical tabs only peek open on hover, the pinned tabs keep their rows, one tab each, rather than
    // forming the grid, so no tab moves out from under the pointer.
    void set_pinned_tabs_in_rows(bool);
    void set_vertical_tabs_position(WebView::VerticalTabsPosition);
    void refresh_tab_layout();
    void did_replace_tab(Tab const& old_tab, Tab& new_tab);
    // After a tab is closed with a click, the tabs keep their width until the pointer leaves the tab bar, so the next
    // close button lands under the pointer.
    void lock_tab_widths();
    void recreate_icons();
    int pinned_tab_count() const;

    TabBarButton* tab_close_button(int index) const;
    void set_tab_close_button(int index, TabBarButton*);
    TabBarButton* tab_audio_button(int index) const;
    void set_tab_audio_button(int index, TabBarButton*);

    void update_loading_ring_animation();
    void update_capture_indicators();
    int horizontal_pinned_tabs_width() const;
    // How far the end of the horizontal tabs is from where it settles, while tabs open and close.
    int horizontal_tabs_end_offset() const;
    // A horizontal tab that closes shrinks away as the others close the gap.
    void prepare_for_tab_removal(int index);

    int drop_index_at(QPoint const&) const;
    void update_drop_preview(QPoint const&);
    void hide_drop_preview();

private:
    virtual QSize sizeHint() const override;
    virtual QSize minimumSizeHint() const override;
    virtual QSize tabSizeHint(int index) const override;

    virtual void resizeEvent(QResizeEvent*) override;
    virtual void tabLayoutChange() override;
    virtual void tabInserted(int index) override;
    virtual void tabRemoved(int index) override;

    virtual bool event(QEvent*) override;
    virtual void paintEvent(QPaintEvent*) override;
    virtual void contextMenuEvent(QContextMenuEvent* event) override;
    virtual void dragEnterEvent(QDragEnterEvent*) override;
    virtual void dragLeaveEvent(QDragLeaveEvent*) override;
    virtual void dragMoveEvent(QDragMoveEvent*) override;
    virtual void dropEvent(QDropEvent*) override;
    virtual bool eventFilter(QObject*, QEvent*) override;
    virtual void enterEvent(QEnterEvent*) override;
    virtual void leaveEvent(QEvent*) override;
    virtual void mouseDoubleClickEvent(QMouseEvent*) override;
    virtual void mousePressEvent(QMouseEvent*) override;
    virtual void mouseMoveEvent(QMouseEvent*) override;
    virtual void mouseReleaseEvent(QMouseEvent*) override;
    virtual void wheelEvent(QWheelEvent*) override;

    // How far a tab moves, and how much it grows, while tabs make way for a dragged tab.
    struct TabShift {
        qreal x_offset { 0 };
        qreal y_offset { 0 };
        qreal width_delta { 0 };
        qreal height_delta { 0 };
    };
    struct DropPreview {
        Vector<TabShift> tab_shifts;
        qreal strip_growth { 0 };
        qreal pinned_region_growth { 0 };
    };

    Optional<int> dragged_tab_index() const;
    bool dragging_pinned_tab() const;
    QRect incoming_drop_layout_rect(int position, int slot) const;
    int drop_slot_at(QPoint const&) const;
    void set_drop_slot(Optional<int>);
    void clear_drop_preview();
    DropPreview drop_preview_for_slot(Optional<int>) const;
    DropPreview current_drop_preview() const;
    TabShift current_tab_shift(int index) const;
    qreal current_strip_growth() const;
    qreal current_pinned_region_growth() const;
    QRect shifted_tab_rect(int index) const;
    qreal selection_of(int index) const;
    bool is_growing_horizontal_tab(int index, QRect const& tab_rect) const;
    QRectF horizontal_tab_contents_rect(int index, QRect const& tab_rect) const;
    QRect tab_drag_card_rect(int index) const;
    qreal tab_drag_card_radius() const;
    QPixmap render_tab_drag_pixmap(int index) const;
    void toggle_window_maximized();
    bool start_window_move();
    void start_tab_drag(int index);
    QPoint tab_drag_hot_spot() const;
    void start_strip_drag(int index);
    void update_strip_drag(QPoint position);
    void end_strip_drag();
    void drag_tab_loose(Tab&, QPixmap card);
    void drag_tab_in_own_window(Tab&);
    void start_hover_animation(int tab_index, qreal target_progress);
    void update_layout_animation();
    QRect animated_tab_rect(int index, QRect const& target) const;
    HorizontalTabEndRoom horizontal_tab_end_room(int index) const;

    // Where the pinned tabs sit in vertical tabs: a grid of tiles when expanded, one icon column when collapsed, and a
    // separator below. Its height is 0 when there's no pinned tab.
    struct PinnedRegion {
        int count { 0 };
        int columns { 1 };
        int tile_width { 0 };
        // FlameBird: the width the grid is laid out in, and the height of its rows.
        int grid_width { 0 };
        int tile_height { 0 };
        bool fill_width { false };
        bool centered { false };
        int height { 0 };
        // While the sidebar opens or closes, the tiles move between their grid in the open sidebar, at 0, and the
        // collapsed sidebar's one column, at 1, whose rows are this wide.
        qreal collapsedness { 0 };
        int collapsed_row_width { 0 };
        // The pinned tabs stay in place only while they fit in half the bar's height. Past that, they scroll with the
        // unpinned tabs, so every tab stays within reach.
        bool scrolls { false };
        // FlameBird: the folders below the essentials, from this far down the region, and this tall.
        int folders_top { 0 };
        int folders_height { 0 };

        int fixed_height() const { return scrolls ? 0 : height; }
    };
    PinnedRegion pinned_region() const;
    PinnedRegion pinned_region_for(int pinned_count) const;
    QRect vertical_tab_rect(int index, PinnedRegion const&) const;
    bool pinned_tabs_are_tiles() const;
    int vertical_bar_width() const;
    int vertical_tabs_left() const;

    QRect visual_tab_rect(int index) const;
    int tab_index_at(QPoint const&) const;
    QSize vertical_size_hint(int tab_count) const;
    bool vertical_tabs_are_on_right() const;

    int max_scroll_offset() const;
    void set_scroll_offset(int);

    void set_hovered_tab_index(int);
    qreal loading_ring_opacity(int index) const;
    void ensure_tab_visible(int index);
    struct TabButtons {
        TabBarButton* close { nullptr };
        TabBarButton* audio { nullptr };
    };
    void set_tab_button(int index, TabBarButton* TabButtons::*, TabBarButton*);
    void update_tab_button_geometry();
    TabCaptureIndicator* microphone_indicator(int index) const;
    TabCaptureIndicator* camera_indicator(int index) const;
    int capture_indicator_count(int index) const;
    int horizontal_tab_min_width(int index) const;
    int horizontal_pinned_tab_width(int index) const;
    int horizontal_tab_share() const;

    QPointer<TabWidget> m_tab_widget;

    TabLayout m_tab_layout { TabLayout::Horizontal };
    bool m_pinned_tabs_in_rows { false };
    WebView::VerticalTabsPosition m_vertical_tabs_position { WebView::VerticalTabsPosition::Left };
    int m_available_width { 0 };
    // NB: While locked, the unpinned tabs keep the share of the strip that they had (see horizontal_tab_share()).
    Optional<int> m_locked_tab_width;
    QTimer* m_tab_width_unlock_timer { nullptr };
    int m_hovered_tab_index { -1 };
    int m_hover_animation_tab_index { -1 };
    int m_scroll_offset { 0 };
    qreal m_hover_progress { 0.0 };
    QVariantAnimation* m_hover_animation { nullptr };

    // When another tab is selected, the selected tab's look cross-fades from the one before it.
    QPointer<Tab> m_previously_selected_tab;
    qreal m_selection_progress { 1.0 };
    QVariantAnimation* m_selection_animation { nullptr };

    Optional<int> m_drop_slot;
    DropPreview m_drop_preview_start;
    DropPreview m_drop_preview_target;
    qreal m_drop_preview_progress { 1.0 };
    QVariantAnimation* m_drop_preview_animation { nullptr };

    // When tabs open or close, each one moves from where it was drawn to its new place, and a new one grows into place.
    QVariantAnimation* m_layout_animation { nullptr };
    qreal m_layout_animation_progress { 1.0 };
    // The image of a closing tab, and where it was in the tab bar before any scrolling.
    struct ClosingTab {
        QPixmap image;
        QRect rect;
    };
    Optional<ClosingTab> m_closing_tab;
    // The tab painted as if it were not selected, while a picture of it is taken as it closes.
    int m_tab_painted_unselected { -1 };
    QRect closing_tab_rect() const;
    HashMap<Tab const*, QRect> m_layout_animation_start_rects;
    HashMap<Tab const*, HorizontalTabEndRoom> m_layout_animation_start_end_rooms;
    // The tabs that open, and grow in from nothing, while the tabs move.
    HashTable<Tab const*> m_opening_tabs;
    HashMap<Tab const*, QRect> m_settled_tab_rects;
    HashMap<Tab const*, HorizontalTabEndRoom> m_settled_tab_end_rooms;
    int m_settled_tab_count { 0 };

    QVariantAnimation* m_loading_ring_animation { nullptr };
    HashMap<Tab const*, TabCaptureIndicator*> m_microphone_indicators;
    HashMap<Tab const*, TabCaptureIndicator*> m_camera_indicators;
    QIcon m_fallback_tab_icon;
    QHash<QString, QStaticText> m_tab_title_texts;
    // The tabs whose titles were too long to show in full when last painted.
    HashTable<Tab const*> m_tabs_with_cut_titles;
    QFont m_tab_title_texts_font;
    int m_tab_title_texts_dpi { 0 };
    QPointer<Tab> m_pressed_tab;
    QPoint m_position_in_selected_tab_while_dragging;
    QPoint m_drag_start_position;
    // NB: A tab is dragged within its strip without a drag and drop session. It is drawn as a card that slides along the
    //     strip, until it is pulled out of the strip.
    QWidget* m_strip_drag_card { nullptr };
    QPixmap m_tab_drag_pixmap;
    // Where the card a dragged tab is drawn as sits in the tab.
    QPoint m_tab_drag_card_offset;
    QObject* m_strip_drag_cancellation_filter { nullptr };
};

class TabWidget final : public QWidget {
    Q_OBJECT

    // FlameBird: the sidebar's spaces, folders, split view, media center and auto-hiding (see UI/Qt/FlameBird).
public:
    // Up to four tabs can be split: while any of them is selected, all show together, each in a part of the page that
    // can be split again, side by side or one over the other. The selected one is the one the toolbar works on.
    enum class SplitEdge : u8 {
        Left,
        Right,
        Top,
        Bottom,
    };
    static constexpr size_t MAX_SPLIT_TABS = 4;
    void split_tabs(Tab& left, Tab& right);
    // Splits the part of the page that the target shows, and puts the added tab at the given edge of it.
    bool add_to_split(Tab& target, Tab& added, SplitEdge);
    // Gives the added tab a whole side of the split, as wide as the others together: the rest keeps the middle.
    bool add_to_split_group_edge(Tab& added, SplitEdge);
    void unsplit_tab(Tab&);
    bool is_split(Tab const&) const;
    bool can_add_to_split(Tab const& target) const;
    // The other tabs shown with this one.
    Vector<Tab*> split_companions(Tab const&) const;
    // The splits are kept in the profile, by the tabs' ids in the session, so that they come back with their tabs.
    void schedule_split_views_persist();
    auto const& split_groups() const { return m_split_groups; }
    void restore_split_views();
    // Where each tab of the split lies in the sidebar's box for it, in a square of side 1, and how many rows the box is.
    struct SplitCell {
        Tab* tab { nullptr };
        QRectF unit;
    };
    Vector<SplitCell> split_sidebar_cells(Tab const&) const;
    int split_sidebar_rows(Tab const&) const;
    // A tab dragged from the strip onto an edge of a part of the page splits it there. Without a split, the part is the
    // whole page of the tab selected before it was pressed.
    void set_split_drop_partner(Tab*);
    bool update_split_drop(Tab& dragged, QPoint global_position, bool allowed);
    bool finish_split_drop(Tab& dragged);
    void cancel_split_drop();
    // The sidebar shows the same bookmark hierarchy below the tabs.
    BookmarksBar& sidebar_bookmarks_bar() const { return *m_sidebar_bookmarks_bar; }
    // The row of spaces at the foot of the sidebar.
    void update_space_switcher();
    // The wheel over the space switcher, or a swipe on the touchpad, moves one space at a time.
    void wheel_between_spaces(QWheelEvent const&);
    bool sidebar_contains(QPoint global_position) const;
    // The whole sidebar slides away as another space's comes in. The change begins before the tabs are
    // swapped, and is animated after.
    void begin_space_change();
    void animate_space_change(int direction);
    // What the sidebar shows, as chosen in its Customize view.
    struct SidebarContents {
        bool essentials_as_icons { true };
        bool folders { true };
        bool space_switcher { true };
        bool new_tab_button { true };
        bool operator==(SidebarContents const&) const = default;
    };
    void set_sidebar_contents(SidebarContents);
    SidebarContents const& sidebar_contents() const { return m_sidebar_contents; }
    // The buttons in the sidebar's top row and at its foot, by id (see SidebarButtons.h), in order.
    void set_sidebar_buttons(Vector<String> top_ids, Vector<String> foot_ids);

    // The media center above the spaces, with the video in Picture-in-Picture, what is playing and the
    // tabs that make sound.
    bool vertical_tabs_enabled() const { return m_vertical_tabs_enabled; }
    // The current space's colors, which tint the sidebar.
    Vector<QColor> const& space_colors() const { return m_space_colors; }
    void set_sidebar_pip_widget(QWidget*, Gfx::IntSize aspect_ratio);
    void clear_sidebar_pip_widget(QWidget*);
    void set_sidebar_pip_aspect_ratio(Gfx::IntSize);
    void update_media_center();
    // The open sidebar and the toolbar above the page can hide until the pointer reaches their edge of the
    // window, and then float over the page.
    void set_autohide(bool sidebar, bool toolbar);
    bool autohides_sidebar() const;
    bool autohides_toolbar() const;
    // Shows the hidden sidebar until the pointer leaves it, as if the pointer had reached its edge.
    void reveal_autohidden_sidebar();
    // The address field is about to take focus, so a hidden toolbar or sidebar that holds it shows first.
    void reveal_autohidden_chrome_for_location_editing();

private:
    // Whether the window buttons were placed in one of the sidebar's rows.
    bool sidebar_rows_place_window_controls() const;
    bool sidebar_hides_window_controls() const;
    Optional<bool> sidebar_holds_window_controls() const;
    bool shows_all_tabs_button() const;
    void update_autohide();
    void set_autohidden_sidebar_revealed(bool);
    void set_autohidden_toolbar_revealed(bool);
    bool autohidden_chrome_is_in_use(QWidget const& chrome) const;
    bool toolbar_should_be_visible() const;
    void update_autohidden_toolbar_overlay();
    // Whether any of the auto-hidden sidebar is on screen, including while it slides in or out.
    bool autohidden_sidebar_is_shown() const;
public:
    struct SplitNode {
        AK_ALLOC_WITH_KMALLOC;

        // A leaf shows a tab; any other node splits its part between its two children.
        QPointer<Tab> tab;
        Qt::Orientation orientation { Qt::Horizontal };
        qreal ratio { 0.5 };
        OwnPtr<SplitNode> first;
        OwnPtr<SplitNode> second;
        bool is_leaf() const { return !first; }
    };
    struct SplitGroup {
        OwnPtr<SplitNode> root;
    };
    struct SplitPane {
        Tab* tab { nullptr };
        QRect rect;
    };
    struct SplitDivider {
        SplitNode* node { nullptr };
        QRect area;
        QRect rect;
    };
private:
    Vector<SplitGroup> m_split_groups;
    Vector<QPointer<Tab>> m_split_shown_tabs;
    Vector<QWidget*> m_split_handles;
    bool m_applying_split_layout { false };
    int m_space_wheel_delta { 0 };
    bool m_space_wheel_switched { false };
    i64 m_space_wheel_last_event_ms { 0 };
    QPointer<Tab> m_split_drop_partner;
    QPointer<Tab> m_split_drop_target;
    Optional<SplitEdge> m_split_drop_edge;
    Optional<SplitEdge> m_split_drop_group_edge;
    bool m_split_drop_swap { false };
    QTimer* m_split_views_persist_timer { nullptr };
    QWidget* m_split_drop_preview { nullptr };
    Vector<QPointer<WebContentView>> m_sidebar_floating_split_views;
    void update_split_overlay_insets(int left, int right);
    void initialize_split_view();
    SplitGroup* split_group_of(Tab const*);
    SplitGroup const* split_group_of(Tab const*) const;
    void apply_split_layout();
    void lay_out_split(SplitNode const&, QRect, Vector<SplitPane>&, Vector<SplitDivider>&) const;
    Vector<SplitPane> current_split_panes() const;
    void keep_split_together(SplitGroup&);
    void remove_from_split(Tab&);
    friend class SplitHandle;
    // FlameBird: Split tabs show as rounded cards over the sidebar's background, each with a notch to move, close or
    // maximize it. The corners and notches lie over the pages, which they float over as the sidebar does.
    struct SplitFloatingSurface {
        QPointer<WebContentView> view;
        QPointer<QWidget> surface;
    };
    QWidget* m_split_backdrop { nullptr };
    Vector<QWidget*> m_split_corners;
    Vector<QWidget*> m_split_notches;
    Vector<SplitFloatingSurface> m_split_floating_surfaces;
    QRect m_split_selected_rect;
    void refresh_split_floating_surfaces(Vector<SplitPane> const&);
    void hide_split_chrome();
    void swap_split_tabs(Tab&, Tab&);
    void maximize_split_tab(Tab&);
    void close_split_tab(Tab&);
    void show_split_swap_target(Tab* dragged, QPoint global_position);
    Tab* split_pane_tab_at(QPoint global_position, Tab const* except) const;
    friend class SplitBackdrop;
    friend class SplitNotch;
public:
    void update_split_chrome();
private:
    BookmarksBar* m_sidebar_bookmarks_bar { nullptr };
    QToolButton* m_sidebar_bookmarks_add_button { nullptr };
    QWidget* m_space_switcher { nullptr };
    QWidget* m_media_center { nullptr };
    // Holds the Picture-in-Picture view at the video's aspect ratio.
    SidebarPipFrame* m_sidebar_pip_frame { nullptr };
    // What is playing, with its controls, its volume and the Picture-in-Picture view.
    MediaCard* m_media_card { nullptr };
    // The window the Picture-in-Picture view is in while it is out of the sidebar.
    QPointer<QWidget> m_sidebar_pip_popout;
    Gfx::IntSize m_sidebar_pip_aspect_ratio { 16, 9 };
    // The tab that last made sound, whose volume the card sets.
    QPointer<Tab> m_media_tab;
    Tab* media_card_tab() const;
    void pop_out_sidebar_pip();
    void return_sidebar_pip();
    QPointer<QWidget> m_sidebar_pip;
    QWidget* m_media_center_rows { nullptr };
    // With the tabs along the top, the current space shows as a button before them, with a menu of the others.
    QToolButton* m_space_button { nullptr };
    // One slide per part of the chrome that shows the space: the sidebar (or the strip of tabs), and the toolbar and
    // bookmarks bar when they are outside it.
    Vector<QPointer<QWidget>> m_space_slides;
    QWidget* space_change_target() const;
    Vector<QWidget*> space_change_targets() const;
    QPixmap picture_for_space_change(QWidget& target) const;
    // Whether the pictures of a space change include the address field's panel, which otherwise stays live above them.
    void update_space_button();
    SidebarContents m_sidebar_contents;
    Vector<String> m_sidebar_top_buttons { "menu"_string, "spacer"_string, "navigation"_string, "window-controls"_string };
    Vector<QToolButton*> m_sidebar_top_extra_buttons;
    // The current space's colors, which tint the sidebar or the strip of tabs.
    Vector<QColor> m_space_colors;
    bool m_is_private_window { false };
    // Moves between the spaces with the mouse's back and forward buttons over the sidebar.
    QObject* m_sidebar_mouse_navigation_filter { nullptr };
    void install_sidebar_mouse_navigation();
    // The page the floating auto-hidden sidebar lies over, which paints itself so that it shows around the sidebar.
    QPointer<WebContentView> m_sidebar_floating_view;
    bool m_autohide_sidebar { false };
    bool m_autohide_toolbar { false };
    bool m_autohidden_sidebar_revealed { false };
    bool m_autohidden_toolbar_revealed { false };
    // How many polls in a row the pointer has been away from the revealed chrome.
    int m_autohidden_sidebar_idle_polls { 0 };
    int m_autohidden_toolbar_idle_polls { 0 };
    QTimer* m_autohide_poll_timer { nullptr };
    // How far the auto-hidden sidebar has slid in, from 0 when hidden to 1 when fully shown.
    QVariantAnimation* m_autohidden_sidebar_animation { nullptr };
    qreal m_autohidden_sidebar_progress { 0 };
    void initialize_sidebar_footer();
    void initialize_sidebar_sections();
    void initialize_media_center();
    void initialize_autohide();
    bool filter_sidebar_event(QObject*, QEvent*);
    void lay_out_sidebar_top_row(QHBoxLayout*);
    void lay_out_sidebar_sections();
    void paint_floating_sidebar(QPainter&);
    void set_sidebar_column_geometry(QRect chrome_rect);
    void update_sidebar_floating_view(int index);

    // End of FlameBird.

public:
    AK_ALLOC_WITH_KMALLOC;

    TabWidget(WebView::IsPrivate, QWidget* parent);

    LadybirdButton& ladybird_button() const { return *m_ladybird_button; }

    TabBar* tab_bar() const { return m_tab_bar; }

    // Whether a tab dragged to a position, in the given widget, lands in the tab strip rather than leaving it.
    bool tab_drop_area_contains(QWidget const&, QPoint position) const;

    void add_tab(Tab* widget, QString const& label);
    void insert_tab(int index, Tab* widget, QString const& label);
    ScopeGuard<Function<void()>> defer_tab_updates();
    bool tab_updates_deferred() const { return m_tab_updates_deferred; }
    void remove_tab(int index);
    Tab* take_tab(int index);
    // Another tab stands in for the one at the index, which keeps its place in the tab bar rather than closing.
    Tab* replace_tab(int index, Tab* widget);

    int count() const { return m_tab_bar->count(); }

    int current_index() const { return m_tab_bar->currentIndex(); }
    void set_current_index(int index) { m_tab_bar->setCurrentIndex(index); }

    Tab* tab(int index) const { return as<Tab>(m_stacked_widget->widget(index)); }
    void set_current_tab(Tab*);

    WindowToolbar& toolbar() const { return *m_toolbar; }
    BookmarksBar& bookmarks_bar() const { return m_bookmarks_bar->bar(); }
    void update_bookmarks_bar_visibility();

    int index_of(Tab* widget) const;

    void set_tab_text(int index, QString const& text);
    void set_tab_tooltip(int index, QString const& tip) { m_tab_bar->setTabToolTip(index, tip); }
    void set_tab_icon(int index, QIcon const& icon);

    void set_tab_bar_visible(bool visible);

    enum class NotificationBarSlot : u8 {
        SandboxOff,
        CpuPainting,
    };
    void show_notification_bar(NotificationBarSlot, QString const& message, Vector<NotificationBar::Button> = {}, Function<void()> on_close = {});
    void hide_notification_bar(NotificationBarSlot);
    void update_cpu_painting_bar();

    void set_new_tab_action(QAction* action);
    void set_window_controls_visible(bool);
    void window_control_buttons_changed();
    void update_window_button_icons();
    void set_vertical_tabs_enabled(bool);
    void set_everything_in_sidebar(bool);
    void set_vertical_tabs_expanded(bool);
    void set_vertical_tabs_expand_on_hover(bool);
    Function<void()> on_vertical_tabs_toggle_requested;
    // How strongly the vertical tabs' titles show, which they don't for long once the sidebar starts to collapse.
    qreal vertical_tab_title_opacity() const;
    bool vertical_tabs_are_toggling() const { return m_vertical_tabs_toggling; }
    qreal vertical_tabs_toggle_collapsedness() const;
    int vertical_tabs_toggle_open_tab_width() const;
    int vertical_tabs_toggle_collapsed_tab_width() const;
    void set_vertical_tabs_position(WebView::VerticalTabsPosition);
    bool can_expand_vertical_tabs_on_hover() const;
    void update_tab_button_visibility();
    void update_tab_layout();
    void place_horizontal_new_tab_button();
    int horizontal_tab_strip_drag_space() const;
    void update_toolbar_button_visibility();
    void show_all_tabs();
    void update_all_tabs_entries();
    void update_all_tabs_entries_soon();

signals:
    void current_tab_changed(int index);
    void tab_close_requested(int index);

protected:
    virtual void dragEnterEvent(QDragEnterEvent*) override;
    virtual void dragLeaveEvent(QDragLeaveEvent*) override;
    virtual void dragMoveEvent(QDragMoveEvent*) override;
    virtual void dropEvent(QDropEvent*) override;
    virtual bool event(QEvent* event) override;
    virtual bool eventFilter(QObject*, QEvent*) override;
    virtual void resizeEvent(QResizeEvent*) override;

private:
    TabLayout current_tab_layout() const;
    QWidget* tab_drag_area_widget() const;
    bool vertical_tabs_effectively_expanded() const;
    bool cursor_is_over_vertical_tabs() const;
    bool vertical_tabs_are_on_right() const;
    bool window_controls_are_on_left() const;
    int vertical_tabs_layout_width() const;
    bool should_show_window_controls_in_tab_toolbar() const;
    bool vertical_tabs_hold_window_controls() const;
    int sidebar_ladybird_button_inset(bool after_window_controls) const;
    bool toolbar_is_in_sidebar() const;
    int vertical_tabs_header_spacing() const;
    int minimum_vertical_tabs_expanded_width() const;
    int vertical_tabs_expanded_width() const;

    void rebuild_layout();
    void rebuild_layout_for_horizontal_tabs();
    bool sidebar_toggle_stays_in_corner() const;
    int sidebar_footer_reserved_height() const;
    bool bookmarks_are_in_sidebar() const;
    void place_all_tabs_and_sidebar_toggle();
    void place_sidebar_toggle_in_corner();
    void place_toolbar_sidebar_buttons();
    void float_sidebar_buttons_while_toggling();
    bool slides_page_with_toggling_sidebar() const;
    void slide_page_with_toggling_sidebar();
    bool toggle_moves_toolbar() const;
    int sidebar_opening_time() const;
    int toolbar_row_height_while_toggling() const;
    void move_toolbar_with_toggling_sidebar();
    QWidget* m_floating_buttons_strip { nullptr };
    QLabel* m_floating_window_controls { nullptr };
    QLabel* m_floating_ladybird_button { nullptr };
    QLabel* m_floating_all_tabs_button { nullptr };
    QLabel* m_floating_sidebar_toggle { nullptr };
    // Where the toolbar's slot for the buttons ends when the sidebar starts to open, in the window. The slot keeps
    // ending there until the sidebar is open, so the toolbar's other buttons stay in place under the sidebar.
    void rebuild_layout_for_vertical_tabs();
    void rebuild_page_column();
    void add_page_to_page_column();
    void place_toolbar_over_page_column();
    void update_vertical_tabs_column_margins();
    void paint_vertical_tabs_column();
    void update_toolbar_window_controls_visibility();
    int current_vertical_tabs_width() const;
    void apply_vertical_tabs_expanded_width(int width);
    void persist_vertical_tabs_expanded_width();
    void update_vertical_tabs_resize_handle();
    void update_vertical_tabs_content_separator();
    void set_resize_handle_property(char const* property, bool enabled);
    void update_vertical_tabs_hover_layout();
    QRect vertical_tabs_chrome_rect() const;
    int vertical_tabs_tab_width() const;
    void update_vertical_tabs_button_layout();
    void update_tab_chrome_visibility();
    void recreate_icons();
    void update_vertical_tabs_toggle_icon();
    void update_vertical_tabs_toggle_text();
    void update_chrome_style();
    void update_vertical_tabs_overlay_geometry();
    void update_vertical_tabs_content_overlay();
    void set_vertical_tabs_hover_expanded(bool);
    void defer_update_vertical_tabs_hover_expanded();
    void update_vertical_tabs_hover_expanded();
    void toggle_window_maximized();
    bool start_window_move();
    void accept_tab_drag(QDragMoveEvent*, QWidget* target);
    void accept_tab_drop(QDropEvent*, int index);

    TabBar* m_tab_bar { nullptr };
    void size_hidden_pages_like_the_current_one();

    QStackedWidget* m_stacked_widget { nullptr };
    QToolButton* m_new_tab_button { nullptr };
    QToolButton* m_all_tabs_button { nullptr };
    bool m_show_all_tabs_button { true };
    ChromeHeaderButton* m_bookmarks_menu_button { nullptr };
    QMenu* m_bookmarks_menu { nullptr };
    AllTabsPopover* m_all_tabs_popover { nullptr };
    bool m_all_tabs_entries_update_is_pending { false };
    Vector<SessionWindowId> m_recently_closed_unit_ids;
    LadybirdButton* m_ladybird_button { nullptr };
    // The Ladybird button, with the all-tabs button when both are on the left.
    QWidget* m_ladybird_buttons { nullptr };
    ChromeHeaderButton* m_vertical_tabs_toggle_button { nullptr };
    bool m_show_sidebar_button { true };
    // NB: The home button widens the navigation buttons that the open sidebar holds when everything is in it.
    bool m_show_home_button { false };
    QToolButton* m_minimize_window_button { nullptr };
    QToolButton* m_maximize_window_button { nullptr };
    QToolButton* m_close_window_button { nullptr };
    QWidget* m_window_controls { nullptr };
    WindowControlsReveal* m_window_controls_reveal { nullptr };
    WindowToolbar* m_toolbar { nullptr };
    BookmarksBarContainer* m_bookmarks_bar { nullptr };
    QWidget* m_notification_bar_column { nullptr };
    QBoxLayout* m_notification_bar_column_layout { nullptr };
    Array<NotificationBar*, 2> m_notification_bars {};
    QWidget* m_page_column { nullptr };
    QWidget* m_toolbar_placeholder { nullptr };
    bool m_toolbar_follows_page_column { false };
    QWidget* m_tab_bar_row { nullptr };
    QWidget* m_vertical_tabs_reserved_space { nullptr };
    QWidget* m_vertical_tab_bar_column { nullptr };
    QWidget* m_vertical_tabs_content_separator { nullptr };
    QWidget* m_collapsed_sidebar_top_edge { nullptr };
    QWidget* m_vertical_tabs_resize_handle { nullptr };
    QWidget* m_vertical_tabs_content { nullptr };
    QTimer* m_vertical_tabs_hover_expand_timer { nullptr };
    QTimer* m_vertical_tabs_hover_collapse_timer { nullptr };
    QVariantAnimation* m_vertical_tabs_hover_expand_animation { nullptr };
    QBoxLayout* m_main_layout { nullptr };
    QBoxLayout* m_tab_bar_row_layout { nullptr };
    QBoxLayout* m_page_column_layout { nullptr };
    QBoxLayout* m_vertical_tab_bar_column_layout { nullptr };
    QBoxLayout* m_vertical_tabs_content_layout { nullptr };
    QSpacerItem* m_vertical_tabs_header_spacer { nullptr };
    QSpacerItem* m_vertical_tabs_footer_spacer { nullptr };
    bool m_tab_bar_visible { true };
    bool m_window_controls_visible { true };
    bool m_vertical_tabs_enabled { false };
    bool m_everything_in_sidebar { false };
    bool m_vertical_tabs_expanded { true };
    bool m_vertical_tabs_toggle_shows_expanded { true };
    bool m_vertical_tabs_expand_on_hover { false };
    WebView::VerticalTabsPosition m_vertical_tabs_position { WebView::VerticalTabsPosition::Left };
    bool m_vertical_tabs_hover_expanded { false };
    qreal m_vertical_tabs_hover_expand_progress { 0.0 };
    // Opening or closing the sidebar animates its width, from the width it had to the one it will have. The page keeps
    // the room it had until the end.
    QVariantAnimation* m_vertical_tabs_toggle_animation { nullptr };
    qreal m_vertical_tabs_toggle_progress { 1.0 };
    int m_vertical_tabs_toggle_from_width { 0 };
    int m_vertical_tabs_toggle_to_width { 0 };
    int m_vertical_tabs_toggle_layout_width { 0 };
    bool m_vertical_tabs_toggling { false };
    bool m_vertical_tabs_collapse_pending { false };
    // With everything in the sidebar, the toolbar is in its row or in the sidebar while the sidebar toggles, and an
    // empty stand-in for the row shrinks once the toolbar has left it.
    bool m_toggling_toolbar_in_sidebar { false };
    QWidget* m_toolbar_row_backdrop { nullptr };
    bool m_is_resizing_vertical_tabs { false };
    bool m_is_updating_chrome_style { false };
    bool m_tab_updates_deferred { false };
    int m_vertical_tabs_expanded_width { 0 };
    int m_sidebar_footer_width { 0 };
    int m_vertical_tabs_resize_start_global_x { 0 };
    int m_vertical_tabs_resize_start_width { 0 };
};

class TabBarButton final : public QPushButton {
    Q_OBJECT

public:
    AK_ALLOC_WITH_KMALLOC;

    enum class Role : u8 {
        Close,
        Audio,
    };

    // Where the button sits: on a tab of the strip or a pinned tile, on a row of the expanded sidebar, or as a badge on
    // a favicon in the collapsed sidebar.
    enum class Placement : u8 {
        Tab,
        SidebarRow,
        RailBadge,
    };

    // How the button shows: by fading in, or at once and fully opaque, cutting short a fade in progress.
    enum class Reveal : u8 {
        Fade,
        AtOnce,
    };

    TabBarButton(QIcon const& icon, Role, QWidget* parent = nullptr);
    void set_placement(Placement);
    // Shows the button by fading it in, or fades it out and hides it.
    void set_revealed(bool, Reveal = Reveal::Fade);
    // A close button is dimmed, but on the hovered and the selected tabs.
    void set_tab_emphasized(bool);

protected:
    virtual bool event(QEvent* event) override;
    virtual void paintEvent(QPaintEvent*) override;

private:
    void update_size();

    Role m_role { Role::Close };
    Placement m_placement { Placement::Tab };
    bool m_revealed { false };
    bool m_tab_emphasized { false };
    qreal m_opacity { 1 };
    QVariantAnimation* m_reveal_animation { nullptr };
};

// Shows that a tab's page is using the microphone or the camera. It is not a control, so a press on it goes to the tab
// beneath.
// NB: It is a label so that assistive technology reads it as text.
class TabCaptureIndicator final : public QLabel {
    Q_OBJECT

public:
    AK_ALLOC_WITH_KMALLOC;

    enum class Device : u8 {
        Microphone,
        Camera,
    };

    TabCaptureIndicator(Device, QWidget* parent);
    void set_placement(TabBarButton::Placement);

private:
    virtual void paintEvent(QPaintEvent*) override;

    Device m_device;
    TabBarButton::Placement m_placement { TabBarButton::Placement::Tab };
};

}
