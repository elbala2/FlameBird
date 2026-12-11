/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// FlameBird: Two tabs split side by side, with a divider between them.

#include <AK/TemporaryChange.h>
#include <AK/JsonArray.h>
#include <AK/JsonObject.h>
#include <AK/LexicalPath.h>
#include <LibFileSystem/FileSystem.h>
#include <LibWebView/Utilities.h>
#include <AK/Array.h>
#include <AK/Function.h>
#include <AK/QuickSort.h>
#include <AK/ScopeGuard.h>
#include <AK/StdLibExtras.h>
#include <AK/kmalloc.h>
#include <LibCore/EventLoop.h>
#include <LibWebView/HistoryStore.h>
#include <UI/Qt/AllTabsPopover.h>
#include <UI/Qt/Application.h>
#include <UI/Qt/Bookmarks.h>
#include <UI/Qt/BrowserWindow.h>
#include <UI/Qt/FlameBird/SpaceStore.h>
#include <UI/Qt/FlameBird/SpaceTheme.h>
#include <UI/Qt/ChromeLayout.h>
#include <UI/Qt/ChromeStyle.h>
#if defined(USE_DIRECTX)
#    include <UI/Qt/FloatingSurfaceLayer.h>
#endif
#include <UI/Qt/Icon.h>
#include <UI/Qt/LadybirdButton.h>
#include <UI/Qt/FlameBird/MediaCard.h>
#include <UI/Qt/FlameBird/SpaceIcons.h>
#include <UI/Qt/SessionStore.h>
#include <UI/Qt/FlameBird/SidebarButtons.h>
#if defined(AK_OS_MACOS)
#    include <UI/Qt/MacWindow.h>
#endif
#include <UI/Qt/HiddenPageSizing.h>
#include <UI/Qt/Menu.h>
#include <UI/Qt/Motion.h>
#include <UI/Qt/Popover.h>
#include <UI/Qt/StringUtils.h>
#include <UI/Qt/SystemAppearance.h>
#include <UI/Qt/TabBar.h>
#include <UI/Qt/Theme.h>
#if defined(LADYBIRD_HAS_WAYLAND_CLIENT)
#    include <UI/Qt/WaylandWindow.h>
#endif
#include <UI/Qt/WindowControlButton.h>
#include <UI/Qt/WindowControlsReveal.h>

#include <QApplication>
#include <QColorDialog>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDataStream>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEasingCurve>
#include <QEvent>
#include <QFontMetrics>
#include <QGraphicsDropShadowEffect>
#include <QGraphicsOpacityEffect>
#include <QGraphicsPixmapItem>
#include <QGraphicsScene>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QHash>
#include <QImage>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLayoutItem>
#include <QLinearGradient>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QStaticText>
#include <QStyle>
#include <QStyleOptionButton>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariant>
#include <QVariantAnimation>
#include <QWheelEvent>
#include <QWindow>
#include <QtMath>
#include <UI/Qt/HubConnection.h>
#include <UI/Qt/FlameBird/SidebarFolders.h>
#include <UI/Qt/FlameBird/SidebarMetrics.h>
#include <UI/Qt/FlameBird/SidebarPipFrame.h>
#include <UI/Qt/FlameBird/TabBarInternals.h>


namespace Ladybird {

using namespace FlameBird;

// FlameBird: The split tabs are cards with rounded corners, apart from each other and from the window's edges, over the
// sidebar's own background with the space's colors. The selected one has a ring in the accent color.
static constexpr int SPLIT_OUTER_MARGIN = 6;
static constexpr int SPLIT_GAP = 10;
static constexpr qreal SPLIT_RADIUS = 10;
static constexpr int SPLIT_RING_WIDTH = 2;
static constexpr qreal SPLIT_MIN_RATIO = 0.15;
// Near the outer edge of the whole split, a dragged tab takes that whole side instead of half of one part.
static constexpr int SPLIT_GROUP_EDGE_MARGIN = 32;

using SplitNode = TabWidget::SplitNode;
using SplitEdge = TabWidget::SplitEdge;

static size_t leaf_count(SplitNode const& node)
{
    return node.is_leaf() ? 1 : leaf_count(*node.first) + leaf_count(*node.second);
}

static void collect_leaves(SplitNode const& node, Vector<Tab*>& tabs)
{
    if (node.is_leaf()) {
        tabs.append(node.tab.data());
        return;
    }
    collect_leaves(*node.first, tabs);
    collect_leaves(*node.second, tabs);
}

static SplitNode* find_leaf(SplitNode& node, Tab const* tab)
{
    if (node.is_leaf())
        return node.tab == tab ? &node : nullptr;
    if (auto* found = find_leaf(*node.first, tab))
        return found;
    return find_leaf(*node.second, tab);
}

// The leaf's sibling takes the place of their parent.
static bool remove_leaf(OwnPtr<SplitNode>& slot, Tab const* tab)
{
    if (!slot || slot->is_leaf())
        return false;
    if (slot->first->is_leaf() && slot->first->tab == tab) {
        auto sibling = AK::move(slot->second);
        slot = AK::move(sibling);
        return true;
    }
    if (slot->second->is_leaf() && slot->second->tab == tab) {
        auto sibling = AK::move(slot->first);
        slot = AK::move(sibling);
        return true;
    }
    return remove_leaf(slot->first, tab) || remove_leaf(slot->second, tab);
}

static OwnPtr<SplitNode> make_leaf(Tab& tab)
{
    auto leaf = make<SplitNode>();
    leaf->tab = &tab;
    return leaf;
}

// The target's part is split in two, and the added tab takes the half at the edge.
static bool insert_at(OwnPtr<SplitNode>& slot, Tab const& target, Tab& added, SplitEdge edge)
{
    if (!slot)
        return false;
    if (!slot->is_leaf())
        return insert_at(slot->first, target, added, edge) || insert_at(slot->second, target, added, edge);
    if (slot->tab != &target)
        return false;
    auto node = make<SplitNode>();
    node->orientation = (edge == SplitEdge::Left || edge == SplitEdge::Right) ? Qt::Horizontal : Qt::Vertical;
    auto old_leaf = AK::move(slot);
    if (edge == SplitEdge::Left || edge == SplitEdge::Top) {
        node->first = make_leaf(added);
        node->second = AK::move(old_leaf);
    } else {
        node->first = AK::move(old_leaf);
        node->second = make_leaf(added);
    }
    slot = AK::move(node);
    return true;
}

// The whole split takes the added tab at one of its sides, as a column or a row of its own.
static bool insert_at_root(OwnPtr<SplitNode>& slot, Tab& added, SplitEdge edge)
{
    if (!slot)
        return false;
    auto node = make<SplitNode>();
    node->orientation = (edge == SplitEdge::Left || edge == SplitEdge::Right) ? Qt::Horizontal : Qt::Vertical;
    auto old_root = AK::move(slot);
    if (edge == SplitEdge::Left || edge == SplitEdge::Top) {
        node->first = make_leaf(added);
        node->second = AK::move(old_root);
    } else {
        node->first = AK::move(old_root);
        node->second = make_leaf(added);
    }
    slot = AK::move(node);
    return true;
}

// The split as it would be without the tab: the tab's sibling takes the place of their parent.
static OwnPtr<SplitNode> clone_without(SplitNode const& node, Tab const* tab)
{
    if (node.is_leaf()) {
        if (!node.tab || node.tab == tab)
            return nullptr;
        return make_leaf(*node.tab);
    }
    auto first = clone_without(*node.first, tab);
    auto second = clone_without(*node.second, tab);
    if (!first)
        return second;
    if (!second)
        return first;
    auto copy = make<SplitNode>();
    copy->orientation = node.orientation;
    copy->ratio = node.ratio;
    copy->first = AK::move(first);
    copy->second = AK::move(second);
    return copy;
}

// Whether the point lies in the band along the outer edge of the whole split.
static bool near_group_edge(QRect const& rect, QPoint point)
{
    auto margin = min(SPLIT_GROUP_EDGE_MARGIN, min(rect.width(), rect.height()) / 4);
    return (point.x() - rect.left() <= margin) || (rect.right() - point.x() <= margin)
        || (point.y() - rect.top() <= margin) || (rect.bottom() - point.y() <= margin);
}

static QRect half_at_edge(QRect const& rect, SplitEdge edge)
{
    switch (edge) {
    case SplitEdge::Left:
        return { rect.left(), rect.top(), rect.width() / 2, rect.height() };
    case SplitEdge::Right:
        return { rect.left() + (rect.width() / 2), rect.top(), rect.width() - (rect.width() / 2), rect.height() };
    case SplitEdge::Top:
        return { rect.left(), rect.top(), rect.width(), rect.height() / 2 };
    case SplitEdge::Bottom:
        return { rect.left(), rect.top() + (rect.height() / 2), rect.width(), rect.height() - (rect.height() / 2) };
    }
    VERIFY_NOT_REACHED();
}

// The edge of the part nearest the point.
static SplitEdge edge_nearest(QRect const& rect, QPoint point)
{
    auto x = rect.width() > 0 ? static_cast<qreal>(point.x() - rect.left()) / rect.width() : 0.5;
    auto y = rect.height() > 0 ? static_cast<qreal>(point.y() - rect.top()) / rect.height() : 0.5;
    auto best = SplitEdge::Right;
    auto distance = 1 - x;
    auto consider = [&](SplitEdge edge, qreal edge_distance) {
        if (edge_distance < distance) {
            distance = edge_distance;
            best = edge;
        }
    };
    consider(SplitEdge::Left, x);
    consider(SplitEdge::Top, y);
    consider(SplitEdge::Bottom, 1 - y);
    return best;
}

static void paint_split_background(QPainter& painter, QWidget const& reference, QRect const& area, Vector<QColor> const& space_colors)
{
    painter.fillRect(area, Theme::chrome(reference).sidebar);
    SpaceTheme::paint_tint(painter, area, space_colors);
}

// A divider between two parts of a split, which is dragged to share the room between them, and double-clicked to share
// it evenly.
class SplitHandle final : public QWidget {
public:
    explicit SplitHandle(TabWidget& tab_widget, QWidget& parent)
        : QWidget(&parent)
        , m_tab_widget(tab_widget)
    {
        setAttribute(Qt::WA_Hover);
        setToolTip("Drag to resize. Double-click to share evenly.");
        hide();
    }

    void set(SplitNode* node, QRect area)
    {
        m_node = node;
        m_area = area;
        setCursor(node && node->orientation == Qt::Vertical ? Qt::SplitVCursor : Qt::SplitHCursor);
        update();
    }

private:
    virtual void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto color = Theme::chrome(*this).text;
        color.setAlpha(m_dragging ? 150 : (underMouse() ? 110 : 55));
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        if (m_node && m_node->orientation == Qt::Vertical) {
            auto grip_width = min(44, width() / 3);
            painter.drawRoundedRect(QRectF((width() - grip_width) / 2.0, (height() - 4) / 2.0, grip_width, 4), 2, 2);
        } else {
            auto grip_height = min(44, height() / 3);
            painter.drawRoundedRect(QRectF((width() - 4) / 2.0, (height() - grip_height) / 2.0, 4, grip_height), 2, 2);
        }
    }

    void set_ratio(qreal ratio)
    {
        if (!m_node)
            return;
        m_node->ratio = clamp(ratio, SPLIT_MIN_RATIO, 1 - SPLIT_MIN_RATIO);
        m_tab_widget.apply_split_layout();
        // The split's box in the sidebar shares its room as the page does.
        if (auto* bar = m_tab_widget.tab_bar())
            bar->update();
        m_tab_widget.schedule_split_views_persist();
    }

    virtual void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        m_dragging = true;
        update();
    }

    virtual void mouseMoveEvent(QMouseEvent* event) override
    {
        if (!m_dragging || !m_node)
            return;
        auto position = mapToParent(event->position().toPoint());
        if (m_node->orientation == Qt::Vertical) {
            if (auto room = m_area.height() - SPLIT_GAP; room > 0)
                set_ratio(static_cast<qreal>(position.y() - m_area.top() - (SPLIT_GAP / 2)) / room);
        } else {
            if (auto room = m_area.width() - SPLIT_GAP; room > 0)
                set_ratio(static_cast<qreal>(position.x() - m_area.left() - (SPLIT_GAP / 2)) / room);
        }
    }

    virtual void mouseReleaseEvent(QMouseEvent*) override
    {
        m_dragging = false;
        update();
    }

    virtual void mouseDoubleClickEvent(QMouseEvent*) override
    {
        set_ratio(0.5);
    }

    TabWidget& m_tab_widget;
    SplitNode* m_node { nullptr };
    QRect m_area;
    bool m_dragging { false };
};

// Where a tab dragged onto the page goes: the half of the part it lands in lights up in the accent color with the tab's
// title, and the rest of the part shows the tab already there. A card dragged by its notch onto another lights that one up.
class SplitDropPreview final : public QWidget {
public:
    explicit SplitDropPreview(QWidget& parent)
        : QWidget(&parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        hide();
    }

    void set(QRect target, QRect highlight, QString dragged_title, QString target_title)
    {
        m_target = target;
        m_highlight = highlight;
        m_dragged_title = AK::move(dragged_title);
        m_target_title = AK::move(target_title);
        update();
    }

private:
    virtual void paintEvent(QPaintEvent*) override
    {
        static constexpr qreal INSET = 8;
        static constexpr qreal RADIUS = 12;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto const& chrome = Theme::chrome(*this);
        auto shade = chrome.toolbar;
        shade.setAlpha(110);
        painter.fillRect(rect(), shade);

        auto target = QRectF(m_target).adjusted(INSET, INSET, -INSET, -INSET);
        auto quiet = chrome.text;
        quiet.setAlpha(28);
        auto edge = chrome.text;
        edge.setAlpha(70);
        painter.setPen(QPen(edge, 1, Qt::DashLine));
        painter.setBrush(quiet);
        painter.drawRoundedRect(target, RADIUS, RADIUS);

        auto highlight = QRectF(m_highlight).adjusted(INSET, INSET, -INSET, -INSET);
        auto accent = Theme::accent();
        auto fill = accent;
        fill.setAlpha(70);
        painter.setPen(QPen(accent, 2));
        painter.setBrush(fill);
        painter.drawRoundedRect(highlight, RADIUS, RADIUS);

        auto title_font = font();
        title_font.setWeight(QFont::DemiBold);
        painter.setFont(title_font);
        auto draw_title = [&](QRectF const& area, QString const& title, QColor color) {
            auto text_rect = area.adjusted(16, 16, -16, -16);
            if (text_rect.width() <= 0 || text_rect.height() <= 0)
                return;
            painter.setPen(color);
            painter.drawText(text_rect, Qt::AlignCenter | Qt::TextWordWrap, QFontMetrics(title_font).elidedText(title, Qt::ElideRight, qRound(text_rect.width())));
        };
        draw_title(highlight, m_dragged_title, chrome.text);
        if (m_highlight != m_target && !m_target_title.isEmpty()) {
            auto rest = QRegion(m_target).subtracted(QRegion(m_highlight)).boundingRect();
            auto muted = chrome.text;
            muted.setAlpha(170);
            draw_title(QRectF(rest).adjusted(INSET, INSET, -INSET, -INSET), m_target_title, muted);
        }
    }

    QRect m_target;
    QRect m_highlight;
    QString m_dragged_title;
    QString m_target_title;
};

class SplitBackdrop final : public QWidget {
public:
    explicit SplitBackdrop(TabWidget& tab_widget, QWidget& parent)
        : QWidget(&parent)
        , m_tab_widget(tab_widget)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        hide();
    }

private:
    virtual void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        paint_split_background(painter, *this, rect(), m_tab_widget.space_colors());
        auto const& selected = m_tab_widget.m_split_selected_rect;
        if (selected.isEmpty())
            return;
        auto ring = Theme::accent();
        ring.setAlpha(200);
        painter.setPen(QPen(ring, SPLIT_RING_WIDTH));
        painter.setBrush(Qt::NoBrush);
        auto outline = QRectF(selected).adjusted(-2, -2, 2, 2);
        painter.drawRoundedRect(outline, SPLIT_RADIUS + 2, SPLIT_RADIUS + 2);
    }

    TabWidget& m_tab_widget;
};

// A corner of a card: the background shows outside the card's rounded corner, over the page.
class SplitCorner final : public QWidget {
public:
    explicit SplitCorner(TabWidget& tab_widget, QWidget& parent)
        : QWidget(&parent)
        , m_tab_widget(tab_widget)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        hide();
    }

    void place(QRect const& card, Qt::Corner corner)
    {
        m_card = card;
        auto side = qCeil(SPLIT_RADIUS);
        auto left = (corner == Qt::TopLeftCorner || corner == Qt::BottomLeftCorner) ? card.left() : card.right() + 1 - side;
        auto top = (corner == Qt::TopLeftCorner || corner == Qt::TopRightCorner) ? card.top() : card.bottom() + 1 - side;
        setGeometry(left, top, side, side);
        update();
    }

private:
    virtual void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath outside;
        outside.addRect(QRectF(rect()));
        QPainterPath card;
        card.addRoundedRect(QRectF(m_card.translated(-pos())), SPLIT_RADIUS, SPLIT_RADIUS);
        painter.setClipPath(outside.subtracted(card));
        // NB: The background is painted as the backdrop paints it, so that the two meet without a seam.
        painter.translate(-pos());
        if (auto* parent = parentWidget())
            paint_split_background(painter, *this, parent->rect(), m_tab_widget.space_colors());
    }

    TabWidget& m_tab_widget;
    QRect m_card;
};

// A small notch at the top left corner of a card. Under the pointer, it opens into buttons to drag the card onto another
// one, which trade places, to give it the whole window, and to close it.
class SplitNotch final : public QWidget {
public:
    explicit SplitNotch(TabWidget& tab_widget, QWidget& parent)
        : QWidget(&parent)
        , m_tab_widget(tab_widget)
    {
        setAttribute(Qt::WA_Hover);
        setMouseTracking(true);
        hide();
    }

    void set_tab(Tab* tab, QRect const& card)
    {
        m_tab = tab;
        m_card = card;
        place();
    }

private:
    static constexpr int COLLAPSED_WIDTH = 34;
    static constexpr int COLLAPSED_HEIGHT = 14;
    static constexpr int BUTTON_SIDE = 24;
    static constexpr int PADDING = 3;
    static constexpr int BUTTON_COUNT = 3;
    enum class Button : u8 {
        Drag,
        Maximize,
        Close,
    };

    void place()
    {
        auto expanded_size = QSize((BUTTON_COUNT * BUTTON_SIDE) + (2 * PADDING), BUTTON_SIDE + (2 * PADDING));
        auto size = m_expanded ? expanded_size : QSize(COLLAPSED_WIDTH, COLLAPSED_HEIGHT);
        setGeometry(m_card.left() + 12, m_card.top() + (m_expanded ? 6 : 4), size.width(), size.height());
        update();
    }

    Optional<Button> button_at(QPoint position) const
    {
        if (!m_expanded || position.x() < PADDING)
            return {};
        auto index = (position.x() - PADDING) / BUTTON_SIDE;
        if (index < 0 || index >= BUTTON_COUNT)
            return {};
        return static_cast<Button>(index);
    }

    QRect button_rect(Button button) const
    {
        return { PADDING + (static_cast<int>(button) * BUTTON_SIDE), PADDING, BUTTON_SIDE, BUTTON_SIDE };
    }

    virtual void enterEvent(QEnterEvent*) override
    {
        m_expanded = true;
        place();
    }

    virtual void leaveEvent(QEvent*) override
    {
        if (m_dragging)
            return;
        m_expanded = false;
        m_hovered = {};
        place();
    }

    virtual void mouseMoveEvent(QMouseEvent* event) override
    {
        if (m_dragging) {
            m_tab_widget.show_split_swap_target(m_tab, event->globalPosition().toPoint());
            return;
        }
        auto hovered = button_at(event->position().toPoint());
        if (hovered != m_hovered) {
            m_hovered = hovered;
            setCursor(hovered == Button::Drag ? Qt::OpenHandCursor : Qt::ArrowCursor);
            update();
        }
    }

    virtual void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        m_pressed = button_at(event->position().toPoint());
        if (m_pressed == Button::Drag) {
            m_dragging = true;
            setCursor(Qt::ClosedHandCursor);
        }
    }

    virtual void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        auto pressed = AK::exchange(m_pressed, {});
        QPointer<Tab> tab = m_tab;
        if (AK::exchange(m_dragging, false)) {
            setCursor(Qt::OpenHandCursor);
            if (tab)
                m_tab_widget.update_split_drop(*tab, event->globalPosition().toPoint(), true);
            if (!tab || !m_tab_widget.finish_split_drop(*tab))
                m_tab_widget.cancel_split_drop();
            if (!rect().contains(event->position().toPoint())) {
                m_expanded = false;
                m_hovered = {};
                place();
            }
            return;
        }
        if (!tab || !pressed.has_value() || button_at(event->position().toPoint()) != pressed)
            return;
        if (*pressed == Button::Maximize)
            m_tab_widget.maximize_split_tab(*tab);
        else if (*pressed == Button::Close)
            m_tab_widget.close_split_tab(*tab);
    }

    virtual void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto const& chrome = Theme::chrome(*this);
        if (!m_expanded) {
            auto pill = chrome.text;
            pill.setAlpha(90);
            painter.setPen(Qt::NoPen);
            painter.setBrush(pill);
            painter.drawRoundedRect(QRectF((width() - 24) / 2.0, (height() - 5) / 2.0, 24, 5), 2.5, 2.5);
            return;
        }
        auto background = chrome.toolbar;
        background.setAlpha(240);
        painter.setPen(QPen(chrome.separator, 1));
        painter.setBrush(background);
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), height() / 2.0, height() / 2.0);

        for (auto button : { Button::Drag, Button::Maximize, Button::Close }) {
            auto area = button_rect(button);
            if (m_hovered == button) {
                auto hover = chrome.text;
                hover.setAlpha(28);
                painter.setPen(Qt::NoPen);
                painter.setBrush(hover);
                painter.drawEllipse(QRectF(area).adjusted(2, 2, -2, -2));
            }
            auto ink = chrome.text;
            ink.setAlpha(m_hovered == button ? 230 : 170);
            if (button == Button::Drag) {
                // Six dots, as a grip.
                painter.setPen(Qt::NoPen);
                painter.setBrush(ink);
                auto center = QRectF(area).center();
                for (int column = 0; column < 2; ++column) {
                    for (int row = 0; row < 3; ++row)
                        painter.drawEllipse(QPointF(center.x() - 2.5 + (column * 5), center.y() - 5 + (row * 5)), 1.4, 1.4);
                }
                continue;
            }
            auto icon = create_chrome_icon(button == Button::Maximize ? ChromeIcon::WindowMaximize : ChromeIcon::Close, ink);
            auto icon_rect = QRect(0, 0, 14, 14);
            icon_rect.moveCenter(area.center());
            icon.paint(&painter, icon_rect);
        }
    }

    TabWidget& m_tab_widget;
    QPointer<Tab> m_tab;
    QRect m_card;
    bool m_expanded { false };
    bool m_dragging { false };
    Optional<Button> m_hovered;
    Optional<Button> m_pressed;
};

void TabWidget::initialize_split_view()
{
    m_split_backdrop = new SplitBackdrop(*this, *m_stacked_widget);
    m_split_drop_preview = new SplitDropPreview(*m_stacked_widget);
    for (size_t index = 0; index < MAX_SPLIT_TABS; ++index) {
        for (int corner = 0; corner < 4; ++corner)
            m_split_corners.append(new SplitCorner(*this, *m_stacked_widget));
        m_split_notches.append(new SplitNotch(*this, *m_stacked_widget));
    }
    for (size_t index = 0; index + 1 < MAX_SPLIT_TABS; ++index)
        m_split_handles.append(new SplitHandle(*this, *m_stacked_widget));
    // Clicking into another part of a split selects its tab.
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* now) {
        if (!now)
            return;
        for (auto const& shown : m_split_shown_tabs) {
            if (shown && shown->isAncestorOf(now)) {
                set_current_tab(shown);
                return;
            }
        }
    });
}

TabWidget::SplitGroup* TabWidget::split_group_of(Tab const* tab)
{
    if (!tab)
        return nullptr;
    for (auto& group : m_split_groups) {
        if (group.root && find_leaf(*group.root, tab))
            return &group;
    }
    return nullptr;
}

TabWidget::SplitGroup const* TabWidget::split_group_of(Tab const* tab) const
{
    return const_cast<TabWidget*>(this)->split_group_of(tab);
}

bool TabWidget::is_split(Tab const& tab) const
{
    return split_group_of(&tab) != nullptr;
}

bool TabWidget::can_add_to_split(Tab const& target) const
{
    auto const* group = split_group_of(&target);
    return !group || leaf_count(*group->root) < MAX_SPLIT_TABS;
}

Vector<Tab*> TabWidget::split_companions(Tab const& tab) const
{
    Vector<Tab*> companions;
    auto const* group = split_group_of(&tab);
    if (!group)
        return companions;
    Vector<Tab*> leaves;
    collect_leaves(*group->root, leaves);
    for (auto* leaf : leaves) {
        if (leaf && leaf != &tab)
            companions.append(leaf);
    }
    return companions;
}

// In the sidebar's box, the parts side by side share its width evenly, and the box is as many rows tall as the split
// has parts one over another.
static int split_unit_rows(SplitNode const& node)
{
    if (node.is_leaf())
        return 1;
    auto first = split_unit_rows(*node.first);
    auto second = split_unit_rows(*node.second);
    return node.orientation == Qt::Vertical ? first + second : max(first, second);
}

static int split_unit_columns(SplitNode const& node)
{
    if (node.is_leaf())
        return 1;
    auto first = split_unit_columns(*node.first);
    auto second = split_unit_columns(*node.second);
    return node.orientation == Qt::Horizontal ? first + second : max(first, second);
}

// The box shares its room as the page does, but never so unevenly that a tab's title no longer fits in its part.
static qreal box_share(qreal ratio, int first_units, int second_units)
{
    auto total = static_cast<qreal>(first_units + second_units);
    auto lowest = 0.6 * first_units / total;
    auto highest = 1 - (0.6 * second_units / total);
    return clamp(ratio, lowest, highest);
}

static void lay_out_unit(SplitNode const& node, QRectF rect, Vector<TabWidget::SplitCell>& cells)
{
    if (node.is_leaf()) {
        cells.append({ node.tab.data(), rect });
        return;
    }
    if (node.orientation == Qt::Vertical) {
        auto share = box_share(node.ratio, split_unit_rows(*node.first), split_unit_rows(*node.second));
        lay_out_unit(*node.first, { rect.left(), rect.top(), rect.width(), rect.height() * share }, cells);
        lay_out_unit(*node.second, { rect.left(), rect.top() + (rect.height() * share), rect.width(), rect.height() * (1 - share) }, cells);
    } else {
        auto share = box_share(node.ratio, split_unit_columns(*node.first), split_unit_columns(*node.second));
        lay_out_unit(*node.first, { rect.left(), rect.top(), rect.width() * share, rect.height() }, cells);
        lay_out_unit(*node.second, { rect.left() + (rect.width() * share), rect.top(), rect.width() * (1 - share), rect.height() }, cells);
    }
}

Vector<TabWidget::SplitCell> TabWidget::split_sidebar_cells(Tab const& tab) const
{
    Vector<SplitCell> cells;
    if (auto const* group = split_group_of(&tab))
        lay_out_unit(*group->root, { 0, 0, 1, 1 }, cells);
    return cells;
}

int TabWidget::split_sidebar_rows(Tab const& tab) const
{
    auto const* group = split_group_of(&tab);
    return group ? split_unit_rows(*group->root) : 1;
}

// The tabs of a split sit together in the tab strip, in the order they show in, from the top left.
void TabWidget::keep_split_together(SplitGroup& group)
{
    Vector<Tab*> leaves;
    collect_leaves(*group.root, leaves);
    int first_index = count();
    for (auto* leaf : leaves) {
        if (!leaf || leaf->is_pinned())
            return;
        first_index = min(first_index, index_of(leaf));
    }
    if (first_index < 0)
        return;
    for (size_t position = 0; position < leaves.size(); ++position) {
        auto index = index_of(leaves[position]);
        auto wanted = first_index + static_cast<int>(position);
        if (index >= 0 && index != wanted)
            m_tab_bar->moveTab(index, wanted);
    }
}

bool TabWidget::add_to_split(Tab& target, Tab& added, SplitEdge edge)
{
    if (&target == &added || index_of(&target) < 0 || index_of(&added) < 0)
        return false;
    // A tab moves out of the split it was in.
    if (is_split(added))
        remove_from_split(added);
    auto* group = split_group_of(&target);
    if (!group) {
        m_split_groups.append({ make_leaf(target) });
        group = &m_split_groups.last();
    } else if (leaf_count(*group->root) >= MAX_SPLIT_TABS) {
        return false;
    }
    if (!insert_at(group->root, target, added, edge))
        return false;
    keep_split_together(*group);
    auto* current = tab(current_index());
    if (!current || !find_leaf(*group->root, current))
        set_current_tab(&target);
    apply_split_layout();
    m_tab_bar->updateGeometry();
    m_tab_bar->update();
    return true;
}

void TabWidget::split_tabs(Tab& left, Tab& right)
{
    (void)add_to_split(left, right, SplitEdge::Right);
}

// With two tabs side by side, one dragged to the bottom edge of the whole split takes the bottom, full width, and the two
// stay together above it.
bool TabWidget::add_to_split_group_edge(Tab& added, SplitEdge edge)
{
    if (index_of(&added) < 0)
        return false;
    // The tabs already in the split, other than the dragged one, keep their places in the middle.
    Tab* target = nullptr;
    if (auto* group = split_group_of(tab(current_index()))) {
        Vector<Tab*> leaves;
        collect_leaves(*group->root, leaves);
        for (auto* leaf : leaves) {
            if (leaf && leaf != &added) {
                target = leaf;
                break;
            }
        }
    }
    if (!target)
        target = tab(current_index());
    if (!target || target == &added)
        return false;
    if (is_split(added))
        remove_from_split(added);
    auto* group = split_group_of(target);
    // A tab on its own has no split yet: it becomes one, the added tab at the given side.
    if (!group)
        return add_to_split(*target, added, edge);
    if (leaf_count(*group->root) >= MAX_SPLIT_TABS)
        return false;
    if (!insert_at_root(group->root, added, edge))
        return false;
    keep_split_together(*group);
    auto* current = tab(current_index());
    if (!current || !find_leaf(*group->root, current))
        set_current_tab(target);
    apply_split_layout();
    m_tab_bar->updateGeometry();
    m_tab_bar->update();
    return true;
}

void TabWidget::remove_from_split(Tab& tab)
{
    auto* group = split_group_of(&tab);
    if (!group)
        return;
    if (group->root->is_leaf() || !remove_leaf(group->root, &tab) || group->root->is_leaf()) {
        auto* root = group->root.ptr();
        m_split_groups.remove_all_matching([&](auto const& other) { return other.root.ptr() == root; });
    }
}

void TabWidget::unsplit_tab(Tab& tab)
{
    remove_from_split(tab);
    apply_split_layout();
    m_tab_bar->updateGeometry();
    m_tab_bar->update();
}

void TabWidget::lay_out_split(SplitNode const& node, QRect rect, Vector<SplitPane>& panes, Vector<SplitDivider>& dividers) const
{
    if (node.is_leaf()) {
        panes.append({ node.tab.data(), rect });
        return;
    }
    if (node.orientation == Qt::Vertical) {
        auto first_height = qRound((rect.height() - SPLIT_GAP) * node.ratio);
        lay_out_split(*node.first, { rect.left(), rect.top(), rect.width(), first_height }, panes, dividers);
        lay_out_split(*node.second, { rect.left(), rect.top() + first_height + SPLIT_GAP, rect.width(), rect.height() - first_height - SPLIT_GAP }, panes, dividers);
        dividers.append({ const_cast<SplitNode*>(&node), rect, { rect.left(), rect.top() + first_height, rect.width(), SPLIT_GAP } });
    } else {
        auto first_width = qRound((rect.width() - SPLIT_GAP) * node.ratio);
        lay_out_split(*node.first, { rect.left(), rect.top(), first_width, rect.height() }, panes, dividers);
        lay_out_split(*node.second, { rect.left() + first_width + SPLIT_GAP, rect.top(), rect.width() - first_width - SPLIT_GAP, rect.height() }, panes, dividers);
        dividers.append({ const_cast<SplitNode*>(&node), rect, { rect.left() + first_width, rect.top(), SPLIT_GAP, rect.height() } });
    }
}

Vector<TabWidget::SplitPane> TabWidget::current_split_panes() const
{
    Vector<SplitPane> panes;
    Vector<SplitDivider> dividers;
    auto const* group = split_group_of(tab(current_index()));
    if (!group)
        return panes;
    auto inner = m_stacked_widget->rect().adjusted(SPLIT_OUTER_MARGIN, SPLIT_OUTER_MARGIN, -SPLIT_OUTER_MARGIN, -SPLIT_OUTER_MARGIN);
    lay_out_split(*group->root, inner, panes, dividers);
    return panes;
}

// The selected tab's split shows all of its tabs together, the selected one marked by a ring in the accent color. Any
// other tab that was shown beside the selected one before is hidden again.
void TabWidget::apply_split_layout()
{
    if (m_applying_split_layout)
        return;
    TemporaryChange applying { m_applying_split_layout, true };

    // A tab that has gone, or left the strip, leaves its split.
    for (auto& group : m_split_groups) {
        Vector<Tab*> leaves;
        collect_leaves(*group.root, leaves);
        for (auto* leaf : leaves) {
            if (!leaf || index_of(leaf) < 0) {
                if (!group.root->is_leaf())
                    remove_leaf(group.root, leaf);
            }
        }
    }
    m_split_groups.remove_all_matching([&](auto const& group) { return !group.root || group.root->is_leaf(); });

    auto* current = this->tab(current_index());
    auto* group = split_group_of(current);
    auto rect = m_stacked_widget->rect();
    Vector<SplitPane> panes;
    Vector<SplitDivider> dividers;
    if (group) {
        auto inner = rect.adjusted(SPLIT_OUTER_MARGIN, SPLIT_OUTER_MARGIN, -SPLIT_OUTER_MARGIN, -SPLIT_OUTER_MARGIN);
        lay_out_split(*group->root, inner, panes, dividers);
    }

    auto shows = [&](Tab const* tab) { return any_of(panes, [&](auto const& pane) { return pane.tab == tab; }); };
    for (auto const& shown : m_split_shown_tabs) {
        if (shown && shown != current && !shows(shown))
            shown->hide();
    }
    m_split_shown_tabs.clear();
    for (auto const& pane : panes) {
        if (pane.tab && pane.tab != current)
            m_split_shown_tabs.append(pane.tab);
    }

    if (!group) {
        for (auto* handle : m_split_handles)
            handle->hide();
        hide_split_chrome();
        if (current && current->geometry() != rect)
            current->setGeometry(rect);
        return;
    }

    // Every part of the split on show loads, as a restored tab waits to be selected otherwise. Once loaded, the parts are
    // laid out again so that their pages get their corners and notches.
    // NB: A page made now keeps a placeholder size until its layout runs and its viewport is pushed, so both are done
    //     once it is in its place.
    Vector<QPointer<Tab>> loaded_now;
    for (auto const& pane : panes) {
        if (pane.tab && !pane.tab->is_loaded()) {
            pane.tab->ensure_loaded();
            loaded_now.append(pane.tab);
        }
    }
    if (!loaded_now.is_empty()) {
        QTimer::singleShot(0, this, [this, loaded_now = AK::move(loaded_now)] {
            apply_split_layout();
            for (auto const& page : loaded_now) {
                if (!page || !page->is_loaded())
                    continue;
                size_hidden_page_like(*page, *page);
                page->view().push_viewport_size();
            }
        });
    }

    for (auto const& pane : panes) {
        pane.tab->setGeometry(pane.rect);
        pane.tab->show();
        if (pane.tab == current)
            m_split_selected_rect = pane.rect;
    }

    m_split_backdrop->setGeometry(rect);
    m_split_backdrop->show();
    m_split_backdrop->lower();
    m_split_backdrop->update();

    Array<Qt::Corner, 4> corners { Qt::TopLeftCorner, Qt::TopRightCorner, Qt::BottomLeftCorner, Qt::BottomRightCorner };
    for (size_t pane_index = 0; pane_index < MAX_SPLIT_TABS; ++pane_index) {
        auto shown = pane_index < panes.size();
        for (size_t corner = 0; corner < corners.size(); ++corner) {
            auto* widget = static_cast<SplitCorner*>(m_split_corners[(pane_index * 4) + corner]);
            if (!shown) {
                widget->hide();
                continue;
            }
            widget->place(panes[pane_index].rect, corners[corner]);
            widget->show();
            widget->raise();
        }
        auto* notch = static_cast<SplitNotch*>(m_split_notches[pane_index]);
        if (!shown) {
            notch->hide();
            continue;
        }
        notch->set_tab(panes[pane_index].tab, panes[pane_index].rect);
        notch->show();
        notch->raise();
    }
    refresh_split_floating_surfaces(panes);

    for (size_t index = 0; index < m_split_handles.size(); ++index) {
        auto* handle = static_cast<SplitHandle*>(m_split_handles[index]);
        if (index >= dividers.size()) {
            handle->set(nullptr, {});
            handle->hide();
            continue;
        }
        handle->set(dividers[index].node, dividers[index].area);
        handle->setGeometry(dividers[index].rect);
        handle->show();
        handle->raise();
    }
    schedule_split_views_persist();
    if (m_split_drop_preview->isVisible())
        m_split_drop_preview->raise();
    // The floating sidebar and the overlay of the expanded sidebar are over all the parts.
    update_vertical_tabs_content_overlay();
}

void TabWidget::set_split_drop_partner(Tab* tab)
{
    m_split_drop_partner = tab;
}

Tab* TabWidget::split_pane_tab_at(QPoint global_position, Tab const* except) const
{
    auto position = m_stacked_widget->mapFromGlobal(global_position);
    for (auto const& pane : current_split_panes()) {
        if (pane.tab != except && pane.rect.contains(position))
            return pane.tab;
    }
    return nullptr;
}

static void show_preview_over_pages(TabWidget& tab_widget, QWidget& preview, Vector<Tab*> const& tabs)
{
    preview.show();
    preview.raise();
    // NB: The pages are surfaces of their own, so the preview is drawn over them as the sidebar is.
    for (auto* tab : tabs) {
        if (tab && tab->is_loaded())
            tab->view().add_floating_surface(preview);
    }
    (void)tab_widget;
}

// A part of the page takes a tab dragged onto it, at the edge nearest the pointer. A tab dragged out of the page, rather
// than onto it, still comes loose into a window of its own.
bool TabWidget::update_split_drop(Tab& dragged, QPoint global_position, bool allowed)
{
    Tab* target = nullptr;
    QRect target_rect;
    auto position = m_stacked_widget->mapFromGlobal(global_position);
    if (allowed && index_of(&dragged) >= 0 && m_stacked_widget->rect().contains(position)) {
        auto panes = current_split_panes();
        if (!panes.is_empty()) {
            auto inner = m_stacked_widget->rect().adjusted(SPLIT_OUTER_MARGIN, SPLIT_OUTER_MARGIN, -SPLIT_OUTER_MARGIN, -SPLIT_OUTER_MARGIN);
            auto* group = split_group_of(tab(current_index()));
            // A tab moved within its own split leaves no hole: the others are taken as they would be without it.
            if (group && find_leaf(*group->root, &dragged)) {
                // NB: In the middle of another part as shown, the two swap places instead.
                for (auto const& pane : panes) {
                    if (pane.tab == &dragged || !pane.tab || !pane.rect.contains(position))
                        continue;
                    auto middle = pane.rect.adjusted(pane.rect.width() * 3 / 10, pane.rect.height() * 3 / 10, -pane.rect.width() * 3 / 10, -pane.rect.height() * 3 / 10);
                    if (!middle.contains(position))
                        break;
                    m_split_drop_target = pane.tab;
                    m_split_drop_edge = {};
                    m_split_drop_group_edge = {};
                    m_split_drop_swap = true;
                    auto* preview = static_cast<SplitDropPreview*>(m_split_drop_preview);
                    preview->set(pane.rect, pane.rect, dragged.title(), {});
                    preview->setGeometry(m_stacked_widget->rect());
                    Vector<Tab*> tabs;
                    for (auto const& shown : panes)
                        tabs.append(shown.tab);
                    show_preview_over_pages(*this, *preview, tabs);
                    return true;
                }
                Vector<SplitPane> remaining;
                Vector<SplitDivider> dividers;
                if (auto rest = clone_without(*group->root, &dragged))
                    lay_out_split(*rest, inner, remaining, dividers);
                panes = AK::move(remaining);
            }
            m_split_drop_swap = false;
            auto leaves = group ? leaf_count(*group->root) : 0;
            auto room_for_one_more = group && (leaves < MAX_SPLIT_TABS || (is_split(dragged) && leaves <= MAX_SPLIT_TABS));
            // Near the outer edge of the whole split, the tab takes that side from end to end.
            if (room_for_one_more && inner.contains(position) && near_group_edge(inner, position)) {
                auto edge = edge_nearest(inner, position);
                m_split_drop_target = nullptr;
                m_split_drop_edge = edge;
                m_split_drop_group_edge = edge;
                auto* preview = static_cast<SplitDropPreview*>(m_split_drop_preview);
                preview->set(inner, half_at_edge(inner, edge), dragged.title(), {});
                preview->setGeometry(m_stacked_widget->rect());
                Vector<Tab*> tabs { &dragged };
                for (auto const& shown : panes)
                    tabs.append(shown.tab);
                show_preview_over_pages(*this, *preview, tabs);
                return true;
            }
            for (auto const& pane : panes) {
                if (pane.tab != &dragged && pane.rect.contains(position) && (can_add_to_split(*pane.tab) || split_group_of(pane.tab) == split_group_of(&dragged))) {
                    target = pane.tab;
                    target_rect = pane.rect;
                }
            }
        } else if (auto* partner = m_split_drop_partner.data(); partner && partner != &dragged && index_of(partner) >= 0) {
            target = partner;
            target_rect = m_stacked_widget->rect();
        }
    }
    if (!target) {
        cancel_split_drop();
        return false;
    }
    auto edge = edge_nearest(target_rect, position);
    m_split_drop_target = target;
    m_split_drop_edge = edge;
    m_split_drop_group_edge = {};
    auto* preview = static_cast<SplitDropPreview*>(m_split_drop_preview);
    preview->set(target_rect, half_at_edge(target_rect, edge), dragged.title(), target->title());
    preview->setGeometry(m_stacked_widget->rect());
    Vector<Tab*> tabs { &dragged, target };
    for (auto const& pane : current_split_panes())
        tabs.append(pane.tab);
    show_preview_over_pages(*this, *preview, tabs);
    return true;
}

// A part dragged by its notch moves as a tab dragged from the sidebar does: onto an edge of another part, along the
// outer edge of the split, or into the middle of another part to swap places with it.
void TabWidget::show_split_swap_target(Tab* dragged, QPoint global_position)
{
    if (!dragged || !update_split_drop(*dragged, global_position, true))
        cancel_split_drop();
}

bool TabWidget::finish_split_drop(Tab& dragged)
{
    auto edge = m_split_drop_edge;
    auto group_edge = m_split_drop_group_edge;
    QPointer<Tab> target = m_split_drop_target;
    auto swap = m_split_drop_swap;
    cancel_split_drop();
    if (swap) {
        if (!target || target == &dragged || index_of(target) < 0)
            return false;
        swap_split_tabs(dragged, *target);
        return true;
    }
    if (!edge.has_value() || index_of(&dragged) < 0)
        return false;
    if (group_edge.has_value()) {
        if (!add_to_split_group_edge(dragged, *group_edge))
            return false;
    } else {
        if (!target || target == &dragged || index_of(target) < 0)
            return false;
        if (!add_to_split(*target, dragged, *edge))
            return false;
    }
    set_current_tab(&dragged);
    apply_split_layout();
    return true;
}

void TabWidget::cancel_split_drop()
{
    m_split_drop_swap = false;
    m_split_drop_target = nullptr;
    m_split_drop_edge = {};
    m_split_drop_group_edge = {};
    if (!m_split_drop_preview || !m_split_drop_preview->isVisible())
        return;
    m_split_drop_preview->hide();
    for (int index = 0; index < count(); ++index) {
        if (auto* page = tab(index); page && page->is_loaded())
            page->view().remove_floating_surface(*m_split_drop_preview);
    }
}

void TabWidget::hide_split_chrome()
{
    m_split_selected_rect = {};
    m_split_backdrop->hide();
    for (auto* corner : m_split_corners)
        corner->hide();
    for (auto* notch : m_split_notches)
        notch->hide();
    refresh_split_floating_surfaces({});
}

// The corners and notch of each card float over its page. A page that loads later gets them once it is laid out again.
void TabWidget::refresh_split_floating_surfaces(Vector<SplitPane> const& panes)
{
    Vector<SplitFloatingSurface> wanted;
    for (size_t pane_index = 0; pane_index < panes.size() && pane_index < MAX_SPLIT_TABS; ++pane_index) {
        auto* tab = panes[pane_index].tab;
        if (!tab || !tab->is_loaded())
            continue;
        for (size_t corner = 0; corner < 4; ++corner)
            wanted.append({ &tab->view(), m_split_corners[(pane_index * 4) + corner] });
        wanted.append({ &tab->view(), m_split_notches[pane_index] });
    }
    auto contains = [](Vector<SplitFloatingSurface> const& list, SplitFloatingSurface const& entry) {
        return any_of(list, [&](auto const& other) { return other.view == entry.view && other.surface == entry.surface; });
    };
    for (auto const& entry : m_split_floating_surfaces) {
        if (entry.view && entry.surface && !contains(wanted, entry))
            entry.view->remove_floating_surface(*entry.surface);
    }
    for (auto const& entry : wanted) {
        if (!contains(m_split_floating_surfaces, entry))
            entry.view->add_floating_surface(*entry.surface, WebContentView::FloatingSurfaceStay::UntilDismissed);
    }
    m_split_floating_surfaces = AK::move(wanted);
}

void TabWidget::update_split_chrome()
{
    if (!m_split_backdrop || !m_split_backdrop->isVisible())
        return;
    m_split_backdrop->update();
    for (auto* corner : m_split_corners)
        corner->update();
}

// Two parts of a split trade their tabs, as do the tabs' places in the strip.
void TabWidget::swap_split_tabs(Tab& first, Tab& second)
{
    auto* group = split_group_of(&first);
    if (!group || group != split_group_of(&second))
        return;
    auto* first_leaf = find_leaf(*group->root, &first);
    auto* second_leaf = find_leaf(*group->root, &second);
    if (!first_leaf || !second_leaf)
        return;
    first_leaf->tab = &second;
    second_leaf->tab = &first;
    keep_split_together(*group);
    apply_split_layout();
    m_tab_bar->update();
}

void TabWidget::maximize_split_tab(Tab& tab)
{
    unsplit_tab(tab);
    set_current_tab(&tab);
}

void TabWidget::close_split_tab(Tab& tab)
{
    if (auto index = index_of(&tab); index >= 0)
        emit tab_close_requested(index);
}

// The parts of a split beside the sidebar are the ones the expanded sidebar lies over.
void TabWidget::update_split_overlay_insets(int left, int right)
{
    auto panes = current_split_panes();
    refresh_split_floating_surfaces(panes);
    auto inner_right = m_stacked_widget->width() - SPLIT_OUTER_MARGIN;
    for (auto const& pane : panes) {
        if (!pane.tab || !pane.tab->is_loaded())
            continue;
        auto touches_left = pane.rect.left() <= SPLIT_OUTER_MARGIN;
        auto touches_right = pane.rect.right() + 1 >= inner_right;
        pane.tab->view().set_vertical_tab_overlay_insets(touches_left && !vertical_tabs_are_on_right() ? left : 0, touches_right && vertical_tabs_are_on_right() ? right : 0);
    }
}


// FlameBird: The splits of every regular window are kept in SplitViews.json, beside Spaces.json. A part names its tab by
// the tab's id in the session, which a restored tab keeps.
static ByteString split_views_path()
{
    auto const& spaces_path = Application::space_store().path();
    if (spaces_path.is_empty())
        return {};
    return LexicalPath::join(LexicalPath::dirname(spaces_path), "SplitViews.json"sv).string();
}

static Optional<JsonObject> split_node_as_json(SplitNode const& node)
{
    JsonObject object;
    if (node.is_leaf()) {
        if (!node.tab)
            return {};
        auto id = node.tab->session_tab_id();
        if (!id.has_value())
            return {};
        object.set("tab"sv, *id);
        return object;
    }
    auto first = split_node_as_json(*node.first);
    auto second = split_node_as_json(*node.second);
    if (!first.has_value() || !second.has_value())
        return {};
    object.set("orientation"sv, node.orientation == Qt::Vertical ? "vertical"sv : "horizontal"sv);
    object.set("ratio"sv, node.ratio);
    object.set("first"sv, first.release_value());
    object.set("second"sv, second.release_value());
    return object;
}

static OwnPtr<SplitNode> split_node_from_json(JsonObject const& object, HashMap<SessionTabId, Tab*> const& tabs, HashTable<Tab*>& used)
{
    if (auto id = object.get_integer<SessionTabId>("tab"sv); id.has_value()) {
        auto tab = tabs.get(*id);
        if (!tab.has_value() || used.contains(*tab))
            return nullptr;
        used.set(*tab);
        return make_leaf(**tab);
    }
    auto first_object = object.get_object("first"sv);
    auto second_object = object.get_object("second"sv);
    if (!first_object.has_value() || !second_object.has_value())
        return nullptr;
    auto first = split_node_from_json(*first_object, tabs, used);
    auto second = split_node_from_json(*second_object, tabs, used);
    if (!first || !second)
        return nullptr;
    auto node = make<SplitNode>();
    auto orientation = object.get_string("orientation"sv);
    node->orientation = orientation.has_value() && *orientation == "vertical"sv ? Qt::Vertical : Qt::Horizontal;
    node->ratio = clamp(object.get_double_with_precision_loss("ratio"sv).value_or(0.5), SPLIT_MIN_RATIO, 1 - SPLIT_MIN_RATIO);
    node->first = AK::move(first);
    node->second = AK::move(second);
    return node;
}

static void persist_split_views()
{
    auto path = split_views_path();
    if (path.is_empty())
        return;
    // NB: Windows that are closing, as when the browser quits, take their tabs away, but not their splits from the file.
    JsonArray groups;
    auto any_window = false;
    for (auto* widget : QApplication::topLevelWidgets()) {
        auto* window = qobject_cast<BrowserWindow*>(widget);
        if (!window || window->is_private() == WebView::IsPrivate::Yes || !window->isVisible())
            continue;
        any_window = true;
        for (auto const& group : window->tab_widget().split_groups()) {
            if (!group.root || group.root->is_leaf())
                continue;
            if (auto object = split_node_as_json(*group.root); object.has_value())
                groups.must_append(object.release_value());
        }
    }
    if (!any_window)
        return;
    JsonObject root;
    root.set("version"sv, 1);
    root.set("splits"sv, AK::move(groups));
    if (auto result = WebView::write_json_file(path, root); result.is_error())
        warnln("Unable to persist the FlameBird split views: {}", result.error());
}

void TabWidget::schedule_split_views_persist()
{
    if (auto* window = qobject_cast<BrowserWindow*>(this->window()); !window || window->is_private() == WebView::IsPrivate::Yes || !window->isVisible())
        return;
    if (!m_split_views_persist_timer) {
        m_split_views_persist_timer = new QTimer(this);
        m_split_views_persist_timer->setSingleShot(true);
        m_split_views_persist_timer->setInterval(400);
        connect(m_split_views_persist_timer, &QTimer::timeout, this, [] { persist_split_views(); });
    }
    m_split_views_persist_timer->start();
}

// The window's restored tabs take the splits they were in again.
void TabWidget::restore_split_views()
{
    auto path = split_views_path();
    if (path.is_empty() || !FileSystem::exists(path))
        return;
    auto json = WebView::read_json_file(path);
    if (json.is_error())
        return;
    auto splits = json.value().get_array("splits"sv);
    if (!splits.has_value())
        return;

    HashMap<SessionTabId, Tab*> tabs;
    for (int index = 0; index < count(); ++index) {
        if (auto* page = tab(index); page && !page->is_pinned() && !is_split(*page)) {
            if (auto id = page->session_tab_id(); id.has_value())
                tabs.set(*id, page);
        }
    }
    auto restored_any = false;
    splits->for_each([&](JsonValue const& value) {
        if (!value.is_object())
            return;
        HashTable<Tab*> used;
        auto root = split_node_from_json(value.as_object(), tabs, used);
        if (!root || root->is_leaf() || leaf_count(*root) > MAX_SPLIT_TABS)
            return;
        for (auto* used_tab : used) {
            if (auto id = used_tab->session_tab_id(); id.has_value())
                tabs.remove(*id);
        }
        m_split_groups.append({ AK::move(root) });
        keep_split_together(m_split_groups.last());
        restored_any = true;
    });
    if (!restored_any)
        return;
    apply_split_layout();
    m_tab_bar->updateGeometry();
    m_tab_bar->update();
}

}
