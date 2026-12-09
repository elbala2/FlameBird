/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/Function.h>
#include <AK/Vector.h>
#include <AK/kmalloc.h>
#include <LibURL/URL.h>

#include <QIcon>
#include <QPointer>
#include <QWidget>

class QLineEdit;
class QVariantAnimation;

namespace Ladybird {

class BrowserWindow;
class Tab;
class WebContentView;

// Runs a callback for each left press on the object it watches, and eats the press when the callback says so.
class PressInterceptor final : public QObject {
public:
    PressInterceptor(QObject& parent, Function<bool()> on_press)
        : QObject(&parent)
        , m_on_press(move(on_press))
    {
    }

private:
    virtual bool eventFilter(QObject*, QEvent*) override;
    Function<bool()> m_on_press;
};

// FlameBird: the address field opens as a box in the middle of the page, as in Arc and Zen. What is typed can go to a
// page or a search, or find an open tab, a bookmark or a page from the history.
class CommandBar final : public QWidget {
    Q_OBJECT

public:
    AK_ALLOC_WITH_KMALLOC;

    explicit CommandBar(BrowserWindow&, QWidget& parent);

    // Opens over the given tab's page, to edit its address. With OpensNewTab::Yes the box starts empty and no tab exists
    // until something is chosen: only then is a new tab opened with it.
    enum class OpensNewTab : u8 {
        No,
        Yes,
    };
    void open(Tab&, OpensNewTab = OpensNewTab::No);
    void close_bar();
    bool is_open() const { return isVisible(); }

private:
    enum class Kind : u8 {
        Go,
        Search,
        SwitchToTab,
        Bookmark,
        History,
    };
    struct Row {
        Kind kind;
        QString title;
        QString detail;
        QIcon icon;
        URL::URL url;
        QPointer<Tab> tab;
    };

    virtual bool eventFilter(QObject*, QEvent*) override;
    virtual void paintEvent(QPaintEvent*) override;
    virtual void mousePressEvent(QMouseEvent*) override;
    virtual void mouseMoveEvent(QMouseEvent*) override;

    void update_rows();
    void place();
    void activate(size_t index);
    int row_at(QPoint) const;
    QRect rows_rect() const;

    BrowserWindow& m_window;
    QLineEdit* m_input { nullptr };
    QPointer<Tab> m_tab;
    OpensNewTab m_opens_new_tab { OpensNewTab::No };
    QPointer<WebContentView> m_floating_view;
    Vector<Row> m_rows;
    size_t m_selected { 0 };
    QVariantAnimation* m_open_animation { nullptr };
    qreal m_open_progress { 1 };
};

}
