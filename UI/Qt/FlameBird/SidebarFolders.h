/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/Optional.h>
#include <AK/String.h>
#include <AK/Vector.h>
#include <AK/kmalloc.h>
#include <UI/Qt/BookmarkStore.h>
#include <QIcon>
#include <QPoint>
#include <QWidget>

namespace Ladybird {

class TabBar;
// FlameBird: the current space's bookmark folders, in the sidebar between the essentials and the tabs. Folders open and
// close in place, and their bookmarks are drawn as tabs: plain while their page is open, muted while it is not.
class SidebarFolders final
    : public QWidget
    , public BookmarkStoreObserver {
public:
    AK_ALLOC_WITH_KMALLOC;

    explicit SidebarFolders(TabBar&);

    int content_height() const;
    void set_root_folder(Optional<String> folder_id, Vector<String> space_folder_ids);
    Optional<String> const& root_folder_id() const { return m_root_folder_id; }
    void refresh();
    // The id of the folder whose row is at the point, where a dragged tab would be filed.
    QString folder_at(QPoint global_position) const;
    void set_drop_folder(QString const& folder_id);

    virtual void bookmarks_changed() override;

private:
    struct Row {
        String id;
        bool is_folder { false };
        int depth { 0 };
        QString title;
        QIcon icon;
        Optional<String> parent_folder_id;
        // A folder's own color, which its icon takes.
        Optional<QColor> color;
    };
    void add_rows(Vector<BookmarkItem> const&, int depth, Optional<String> parent_folder_id);
    int row_at(QPoint) const;

    virtual void paintEvent(QPaintEvent*) override;
    virtual void mousePressEvent(QMouseEvent*) override;
    virtual void mouseReleaseEvent(QMouseEvent*) override;
    virtual void mouseMoveEvent(QMouseEvent*) override;
    virtual void leaveEvent(QEvent*) override;
    virtual void contextMenuEvent(QContextMenuEvent*) override;

    // A bookmark or folder dragged within the list goes where it is dropped: into a folder, or between two rows.
    struct DropSpot {
        Optional<String> folder_id;
        size_t index { 0 };
        // The folder row it would go into, or else where the line between rows is drawn.
        int into_row { -1 };
        int line_y { 0 };
        int line_indent { 0 };
    };
    Optional<DropSpot> drop_spot_at(QPoint) const;
    Optional<size_t> index_in_parent(Row const&) const;
    bool is_inside(Optional<String> const& folder_id, String const& ancestor_id) const;
    void finish_drag(bool drop);

    TabBar& m_tab_bar;
    Vector<Row> m_rows;
    QPoint m_press_position;
    int m_dragged_row { -1 };
    Optional<DropSpot> m_drop_spot;
    Optional<String> m_root_folder_id;
    Vector<String> m_space_folder_ids;
    int m_hovered_row { -1 };
    int m_pressed_row { -1 };
    QString m_drop_folder_id;
};

}
