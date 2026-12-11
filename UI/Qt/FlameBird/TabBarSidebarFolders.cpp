/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// FlameBird: The current space's bookmark folders in the sidebar, between the essentials and the tabs.

#include <AK/TemporaryChange.h>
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
using namespace FlameBird::TabBarInternals;

// The folders' rows are as tall as the tabs, and indented by this much for each folder they are in.
static constexpr int SIDEBAR_FOLDER_INDENT = 14;

static constexpr int SIDEBAR_FOLDER_CHEVRON_SIZE = 8;

// The folders that were closed, which stay closed in every window for as long as the browser runs.
static HashTable<String> s_closed_sidebar_folders;

int TabBar::sidebar_folders_height() const
{
    if (!m_sidebar_folders || !m_shows_sidebar_folders || tab_layout() != TabLayout::VerticalExpanded)
        return 0;
    return m_sidebar_folders->content_height();
}

void TabBar::sidebar_folders_changed()
{
    updateGeometry();
    update_tab_button_geometry();
    update();
}

void TabBar::update_sidebar_folders_geometry()
{
    if (!m_sidebar_folders)
        return;
    auto region = pinned_region();
    if (tab_layout() != TabLayout::VerticalExpanded || region.folders_height <= 0) {
        m_sidebar_folders->hide();
        return;
    }
    QRect geometry {
        vertical_tabs_left(),
        VERTICAL_TAB_BAR_END_ROOM + region.folders_top - (region.scrolls ? m_scroll_offset : 0),
        vertical_bar_width(),
        region.folders_height,
    };
    if (m_sidebar_folders->geometry() != geometry)
        m_sidebar_folders->setGeometry(geometry);
    m_sidebar_folders->show();
    m_sidebar_folders->raise();
}

SidebarFolders::SidebarFolders(TabBar& tab_bar)
    : QWidget(&tab_bar)
    , BookmarkStoreObserver(Application::bookmark_store())
    , m_tab_bar(tab_bar)
{
    setMouseTracking(true);
    setAttribute(Qt::WA_TranslucentBackground);
    hide();
    refresh();
}

int SidebarFolders::content_height() const
{
    return static_cast<int>(m_rows.size()) * VERTICAL_TAB_HEIGHT;
}

void SidebarFolders::set_root_folder(Optional<String> folder_id, Vector<String> space_folder_ids)
{
    if (m_root_folder_id == folder_id && m_space_folder_ids == space_folder_ids)
        return;
    m_root_folder_id = AK::move(folder_id);
    m_space_folder_ids = AK::move(space_folder_ids);
    refresh();
}

void SidebarFolders::add_rows(Vector<BookmarkItem> const& items, int depth, Optional<String> parent_folder_id)
{
    auto& store = Application::bookmark_store();
    for (auto const& item : items) {
        // The spaces' folders, and the essentials' folders shown as tiles above, stay out of the list.
        if (m_space_folder_ids.contains_slow(item.id))
            continue;

        Row row;
        row.id = item.id;
        row.depth = depth;
        row.parent_folder_id = parent_folder_id;
        if (item.is_folder()) {
            row.is_folder = true;
            row.title = qstring_from_ak_string(item.folder().title.value_or("Folder"_string));
            if (auto const& color = item.folder().color; color.has_value()) {
                QColor parsed(qstring_from_ak_string(*color));
                if (parsed.isValid())
                    row.color = parsed;
            }
            m_rows.append(AK::move(row));
            if (!s_closed_sidebar_folders.contains(item.id))
                add_rows(item.folder().children, depth + 1, item.id);
            continue;
        }

        auto const& bookmark = item.bookmark();
        row.title = qstring_from_ak_string(bookmark.title.value_or(bookmark.url.serialize()));
        if (bookmark.favicon_hash.has_value()) {
            if (auto png = store.favicon_png(*bookmark.favicon_hash); png.has_value())
                row.icon = favicon_from_png(png->bytes(), 16);
        }
        m_rows.append(AK::move(row));
    }
}

void SidebarFolders::refresh()
{
    auto previous_height = content_height();
    m_rows.clear();

    auto const* items = &Application::bookmark_store().root_items();
    if (m_root_folder_id.has_value()) {
        if (auto folder = Application::bookmark_store().find_item_by_id(*m_root_folder_id); folder.has_value() && folder->is_folder())
            items = &folder->folder().children;
    }
    add_rows(*items, 0, m_root_folder_id);

    m_hovered_row = -1;
    m_pressed_row = -1;
    if (content_height() != previous_height)
        m_tab_bar.sidebar_folders_changed();
    update();
}

int SidebarFolders::row_at(QPoint position) const
{
    if (position.x() < 0 || position.x() >= width() || position.y() < 0)
        return -1;
    auto row = position.y() / VERTICAL_TAB_HEIGHT;
    return row < static_cast<int>(m_rows.size()) ? row : -1;
}

QString SidebarFolders::folder_at(QPoint global_position) const
{
    if (!isVisible())
        return {};
    auto row = row_at(mapFromGlobal(global_position));
    if (row < 0 || !m_rows[row].is_folder)
        return {};
    return qstring_from_ak_string(m_rows[row].id);
}

void SidebarFolders::bookmarks_changed()
{
    refresh();
    // The essentials follow their bookmarks once the store is done changing.
    QTimer::singleShot(0, this, [this] {
        if (auto* window = qobject_cast<BrowserWindow*>(this->window()))
            window->sync_essentials();
    });
}

void SidebarFolders::set_drop_folder(QString const& folder_id)
{
    if (m_drop_folder_id == folder_id)
        return;
    m_drop_folder_id = folder_id;
    update();
}

void SidebarFolders::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    auto palette = Theme::chrome_palette(*this);
    auto const& chrome = Theme::chrome(*this);
    auto* window = qobject_cast<BrowserWindow*>(this->window());
    auto* current_tab = window ? window->current_tab() : nullptr;
    auto folder_icon = create_chrome_icon(ChromeIcon::Folder, palette);
    auto globe_icon = create_chrome_icon(ChromeIcon::Globe, palette);
    auto title_font = ChromeStyle::chrome_title_font();
    painter.setFont(title_font);
    QFontMetrics metrics(title_font);

    for (int index = 0; index < static_cast<int>(m_rows.size()); ++index) {
        auto const& row = m_rows[index];
        QRect row_rect { 0, index * VERTICAL_TAB_HEIGHT, width(), VERTICAL_TAB_HEIGHT };
        auto shape = tab_card_shape_rect(QRectF(row_rect));
        QPainterPath path;
        path.addRoundedRect(shape, VERTICAL_TAB_RADIUS, VERTICAL_TAB_RADIUS);

        auto* open_tab = !row.is_folder && window ? window->folder_entry_tab(row.id) : nullptr;
        auto is_selected = open_tab && open_tab == current_tab;
        auto is_drop_target = (row.is_folder && qstring_from_ak_string(row.id) == m_drop_folder_id) || (m_drop_spot.has_value() && m_drop_spot->into_row == index);
        // The row being dragged stays faint in its place until it is dropped.
        auto row_opacity = index == m_dragged_row ? 0.35 : 1.0;
        painter.setOpacity(row_opacity);

        if (is_selected) {
            paint_selected_vertical_tab(painter, palette, shape, VERTICAL_TAB_RADIUS);
        } else if (index == m_hovered_row || is_drop_target) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(vertical_tab_hover_surface(palette, 1.0));
            painter.drawPath(path);
        }
        if (is_drop_target) {
            painter.setPen(QPen(Theme::accent(), 1.5));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(path);
        }

        auto contents = shape.toAlignedRect().adjusted(VERTICAL_TAB_CONTENT_LEADING_INSET + (row.depth * SIDEBAR_FOLDER_INDENT), 0, -TAB_CONTENT_HORIZONTAL_INSET, 0);
        QRect icon_rect { contents.left(), contents.top() + ((contents.height() - TAB_ICON_SIZE) / 2), TAB_ICON_SIZE, TAB_ICON_SIZE };
        painter.setOpacity(row_opacity * (row.is_folder || open_tab ? 1.0 : 0.6));
        // A folder's icon shows whether it is open, in the folder's own color when it has one.
        auto& tabler = TablerIcons::the();
        auto folder_icon_index = row.is_folder ? tabler.find(s_closed_sidebar_folders.contains(row.id) ? QStringLiteral("folder") : QStringLiteral("folder-open")) : Optional<size_t> {};
        if (folder_icon_index.has_value()) {
            auto color = row.color.value_or(chrome.text);
            painter.drawPixmap(icon_rect, tabler.pixmap(*folder_icon_index, color, TAB_ICON_SIZE, devicePixelRatioF()));
        } else {
            auto const& icon = row.is_folder ? folder_icon : (row.icon.isNull() ? globe_icon : row.icon);
            icon.paint(&painter, icon_rect);
        }
        painter.setOpacity(row_opacity);
        contents.setLeft(icon_rect.right() + 1 + HORIZONTAL_TAB_CONTENT_GAP);

        if (row.is_folder) {
            // A chevron at the end tells whether the folder is open.
            auto is_open = !s_closed_sidebar_folders.contains(row.id);
            auto center = QPointF(contents.right() - (SIDEBAR_FOLDER_CHEVRON_SIZE / 2.0), contents.center().y() + 0.5);
            auto half = SIDEBAR_FOLDER_CHEVRON_SIZE / 2.0;
            QPainterPath chevron;
            if (is_open) {
                chevron.moveTo(center + QPointF(-half, -half / 2));
                chevron.lineTo(center + QPointF(0, half / 2));
                chevron.lineTo(center + QPointF(half, -half / 2));
            } else {
                chevron.moveTo(center + QPointF(-half / 2, -half));
                chevron.lineTo(center + QPointF(half / 2, 0));
                chevron.lineTo(center + QPointF(-half / 2, half));
            }
            painter.setPen(QPen(chrome.muted, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(chevron);
            contents.setRight(contents.right() - SIDEBAR_FOLDER_CHEVRON_SIZE - HORIZONTAL_TAB_CONTENT_GAP);
        }

        // An open bookmark can be closed from its row, as a tab can.
        if (open_tab && index == m_hovered_row && m_dragged_row < 0) {
            auto close_rect = QRectF(contents.right() - 10, contents.center().y() - 5, 10, 10);
            painter.setPen(QPen(chrome.muted, 1.5, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(close_rect.topLeft(), close_rect.bottomRight());
            painter.drawLine(close_rect.topRight(), close_rect.bottomLeft());
            contents.setRight(contents.right() - 10 - HORIZONTAL_TAB_CONTENT_GAP);
        }

        // A bookmark whose page isn't open is muted, as a tab that waits to load.
        painter.setPen(row.is_folder || open_tab ? chrome.text : chrome.muted);
        painter.drawText(contents, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, metrics.elidedText(row.title, Qt::ElideRight, contents.width()));
        painter.setOpacity(1.0);
    }

    if (m_drop_spot.has_value() && m_drop_spot->into_row < 0) {
        auto left = TAB_CARD_SHAPE_HORIZONTAL_INSET + VERTICAL_TAB_CONTENT_LEADING_INSET + m_drop_spot->line_indent;
        auto y = clamp(m_drop_spot->line_y, 1, height() - 1);
        painter.setPen(QPen(Theme::accent(), 2, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(QPointF(left, y), QPointF(width() - TAB_CARD_SHAPE_HORIZONTAL_INSET - 4, y));
        painter.setBrush(Theme::accent());
        painter.drawEllipse(QPointF(left, y), 2.5, 2.5);
    }
}

Optional<size_t> SidebarFolders::index_in_parent(Row const& row) const
{
    auto& store = Application::bookmark_store();
    Vector<BookmarkItem> const* siblings = &store.root_items();
    if (row.parent_folder_id.has_value()) {
        auto parent = store.find_item_by_id(*row.parent_folder_id);
        if (!parent.has_value() || !parent->is_folder())
            return {};
        siblings = &parent->folder().children;
    }
    for (size_t index = 0; index < siblings->size(); ++index) {
        if ((*siblings)[index].id == row.id)
            return index;
    }
    return {};
}

// Whether the folder is the ancestor, or inside it, as the rows show it.
bool SidebarFolders::is_inside(Optional<String> const& folder_id, String const& ancestor_id) const
{
    auto current = folder_id;
    while (current.has_value()) {
        if (*current == ancestor_id)
            return true;
        auto row = m_rows.find_if([&](auto const& candidate) { return candidate.id == *current; });
        if (row == m_rows.end())
            return false;
        current = row->parent_folder_id;
    }
    return false;
}

Optional<SidebarFolders::DropSpot> SidebarFolders::drop_spot_at(QPoint position) const
{
    if (m_dragged_row < 0 || m_rows.is_empty())
        return {};
    auto const& dragged = m_rows[m_dragged_row];
    auto row_count = static_cast<int>(m_rows.size());
    auto row_index = clamp(position.y() / VERTICAL_TAB_HEIGHT, 0, row_count - 1);
    if (position.y() < 0)
        row_index = 0;
    auto const& row = m_rows[row_index];
    auto row_top = row_index * VERTICAL_TAB_HEIGHT;
    auto offset = position.y() - row_top;

    DropSpot spot;
    if (row.is_folder && row_index != m_dragged_row && offset >= VERTICAL_TAB_HEIGHT / 4 && offset < (VERTICAL_TAB_HEIGHT * 3) / 4 && position.y() >= 0) {
        // Into the folder, at its end.
        auto folder = Application::bookmark_store().find_item_by_id(row.id);
        spot.folder_id = row.id;
        spot.index = folder.has_value() && folder->is_folder() ? folder->folder().children.size() : 0;
        spot.into_row = row_index;
    } else if (offset < VERTICAL_TAB_HEIGHT / 2 || position.y() < 0) {
        auto index = index_in_parent(row);
        if (!index.has_value())
            return {};
        spot.folder_id = row.parent_folder_id;
        spot.index = *index;
        spot.line_y = row_top;
        spot.line_indent = row.depth * SIDEBAR_FOLDER_INDENT;
    } else if (row.is_folder && !s_closed_sidebar_folders.contains(row.id) && row_index != m_dragged_row) {
        // Below an open folder's row is its first place.
        spot.folder_id = row.id;
        spot.index = 0;
        spot.line_y = row_top + VERTICAL_TAB_HEIGHT;
        spot.line_indent = (row.depth + 1) * SIDEBAR_FOLDER_INDENT;
    } else {
        auto index = index_in_parent(row);
        if (!index.has_value())
            return {};
        spot.folder_id = row.parent_folder_id;
        spot.index = *index + 1;
        spot.line_y = row_top + VERTICAL_TAB_HEIGHT;
        spot.line_indent = row.depth * SIDEBAR_FOLDER_INDENT;
    }

    // A folder can't go inside itself.
    if (dragged.is_folder && is_inside(spot.folder_id, dragged.id))
        return {};
    return spot;
}

void SidebarFolders::finish_drag(bool drop)
{
    auto dragged_row = m_dragged_row;
    auto spot = m_drop_spot;
    m_dragged_row = -1;
    m_drop_spot = {};
    m_pressed_row = -1;
    unsetCursor();
    update();
    if (!drop || dragged_row < 0 || !spot.has_value() || dragged_row >= static_cast<int>(m_rows.size()))
        return;

    auto const& dragged = m_rows[dragged_row];
    // A drop where it already is changes nothing.
    if (dragged.parent_folder_id == spot->folder_id) {
        if (auto current = index_in_parent(dragged); current.has_value() && (spot->index == *current || spot->index == *current + 1))
            return;
    }
    auto id = dragged.id;
    auto folder_id = spot->folder_id;
    if (folder_id.has_value()) {
        s_closed_sidebar_folders.remove(*folder_id);
        Application::bookmark_store().move_item(id, *folder_id, spot->index);
    } else {
        Application::bookmark_store().move_item(id, {}, spot->index);
    }
}

void SidebarFolders::mousePressEvent(QMouseEvent* event)
{
    m_pressed_row = event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton ? row_at(event->pos()) : -1;
    m_press_position = event->pos();
    event->accept();
}

void SidebarFolders::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_dragged_row >= 0) {
        finish_drag(event->button() == Qt::LeftButton);
        return;
    }
    auto row_index = row_at(event->pos());
    auto pressed = m_pressed_row;
    m_pressed_row = -1;
    if (row_index < 0 || row_index != pressed)
        return;

    auto row = m_rows[row_index];
    // The middle button closes the open tab of a bookmark, as it closes a tab.
    if (event->button() == Qt::MiddleButton) {
        if (auto* window = qobject_cast<BrowserWindow*>(this->window()); window && !row.is_folder && window->folder_entry_tab(row.id))
            window->close_folder_entry(row.id);
        return;
    }
    if (event->button() != Qt::LeftButton)
        return;

    if (row.is_folder) {
        if (!s_closed_sidebar_folders.remove(row.id))
            s_closed_sidebar_folders.set(row.id);
        refresh();
        return;
    }
    if (auto* window = qobject_cast<BrowserWindow*>(this->window())) {
        // The cross at the end of an open bookmark's row closes its tab.
        auto close_zone_left = width() - TAB_CARD_SHAPE_HORIZONTAL_INSET - TAB_CONTENT_HORIZONTAL_INSET - 14;
        if (window->folder_entry_tab(row.id) && event->pos().x() >= close_zone_left)
            window->close_folder_entry(row.id);
        else
            window->open_folder_entry(row.id);
    }
    update();
}

void SidebarFolders::mouseMoveEvent(QMouseEvent* event)
{
    if (m_dragged_row < 0 && m_pressed_row >= 0 && event->buttons().testFlag(Qt::LeftButton)
        && (event->pos() - m_press_position).manhattanLength() >= QApplication::startDragDistance()) {
        m_dragged_row = m_pressed_row;
        setCursor(Qt::DragMoveCursor);
    }
    if (m_dragged_row >= 0) {
        m_drop_spot = drop_spot_at(event->pos());
        update();
        return;
    }

    auto row = row_at(event->pos());
    if (row != m_hovered_row) {
        m_hovered_row = row;
        update();
    }
    if (row >= 0)
        setToolTip(m_rows[row].title);
}

void SidebarFolders::leaveEvent(QEvent*)
{
    m_hovered_row = -1;
    update();
}

void SidebarFolders::contextMenuEvent(QContextMenuEvent* event)
{
    auto row_index = row_at(event->pos());
    if (row_index < 0) {
        if (auto* window = qobject_cast<BrowserWindow*>(this->window()))
            window->show_sidebar_context_menu(event->globalPos());
        return;
    }
    auto const& row = m_rows[row_index];
    auto item = Application::bookmark_store().find_item_by_id(row.id);
    if (!item.has_value())
        return;
    auto type = row.is_folder ? Bookmarks::ContextMenuType::Folder : Bookmarks::ContextMenuType::Bookmark;
    auto target_folder_id = row.is_folder ? Optional<String> { row.id } : row.parent_folder_id;
    auto& menu = Application::bookmarks().create_context_menu(*this, type, row.id, target_folder_id, row.parent_folder_id);
    menu.setAttribute(Qt::WA_DeleteOnClose);

    // A bookmark at the top of the space's folders is a pinned tab, which can turn back into a plain tab.
    if (!row.is_folder && row.depth == 0) {
        auto* first = menu.actions().value(0);
        auto* unpin = new QAction("Unpin Tab", &menu);
        QPointer<BrowserWindow> window = qobject_cast<BrowserWindow*>(this->window());
        auto bookmark_id = row.id;
        QObject::connect(unpin, &QAction::triggered, this, [window, bookmark_id] {
            if (window)
                window->unpin_folder_entry(bookmark_id);
        });
        menu.insertAction(first, unpin);
        menu.insertSeparator(first);
    }

    // A folder can take a color of its own, which its icon shows.
    if (row.is_folder) {
        auto* color_menu = new QMenu("Color", &menu);
        auto folder_id = row.id;
        auto swatch = [this](QColor const& color) {
            auto ratio = devicePixelRatioF();
            QPixmap pixmap(QSize(14, 14) * ratio);
            pixmap.setDevicePixelRatio(ratio);
            pixmap.fill(Qt::transparent);
            QPainter swatch_painter(&pixmap);
            swatch_painter.setRenderHint(QPainter::Antialiasing);
            if (color.isValid()) {
                swatch_painter.setPen(Qt::NoPen);
                swatch_painter.setBrush(color);
            } else {
                swatch_painter.setPen(QPen(Theme::chrome(*this).muted, 1.2));
                swatch_painter.setBrush(Qt::NoBrush);
            }
            swatch_painter.drawEllipse(QRectF(1, 1, 12, 12));
            return QIcon(pixmap);
        };
        auto current = row.color;
        auto* none = color_menu->addAction(swatch({}), "None");
        none->setCheckable(true);
        none->setChecked(!current.has_value());
        QObject::connect(none, &QAction::triggered, this, [folder_id] { Application::bookmark_store().set_folder_color(folder_id, {}); });
        color_menu->addSeparator();
        static constexpr Array presets {
            std::pair { "Red", 0xef4444 }, std::pair { "Orange", 0xf97316 }, std::pair { "Yellow", 0xeab308 },
            std::pair { "Green", 0x22c55e }, std::pair { "Teal", 0x14b8a6 }, std::pair { "Blue", 0x3b82f6 },
            std::pair { "Purple", 0xa855f7 }, std::pair { "Pink", 0xec4899 },
        };
        for (auto const& [name, rgb] : presets) {
            QColor color = QColor::fromRgb(static_cast<QRgb>(rgb));
            auto* action = color_menu->addAction(swatch(color), name);
            action->setCheckable(true);
            action->setChecked(current.has_value() && current->rgb() == color.rgb());
            QObject::connect(action, &QAction::triggered, this, [folder_id, color] {
                Application::bookmark_store().set_folder_color(folder_id, ak_string_from_qstring(color.name(QColor::HexRgb)));
            });
        }
        color_menu->addSeparator();
        auto* custom = color_menu->addAction("Custom…");
        QPointer<SidebarFolders> self = this;
        QObject::connect(custom, &QAction::triggered, this, [self, folder_id, current] {
            if (!self)
                return;
            auto color = QColorDialog::getColor(current.value_or(Theme::accent()), self, "Folder color");
            if (color.isValid())
                Application::bookmark_store().set_folder_color(folder_id, ak_string_from_qstring(color.name(QColor::HexRgb)));
        });
        auto* first = menu.actions().value(0);
        menu.insertMenu(first, color_menu);
        menu.insertSeparator(first);
    }
    menu.popup(event->globalPos());
}

}
