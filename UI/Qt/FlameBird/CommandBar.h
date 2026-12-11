/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/Function.h>
#include <AK/HashMap.h>
#include <AK/String.h>
#include <AK/Vector.h>
#include <LibWebView/SearchEngine.h>
#include <AK/kmalloc.h>
#include <LibURL/URL.h>

#include <QIcon>
#include <QPointer>
#include <QWidget>

class QPlainTextEdit;
class QHBoxLayout;
class QMenu;
class QTextBrowser;
class QTimer;
class QToolButton;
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

// Runs a callback when the object it watches takes the focus, other than by its window becoming active again or by a
// popup closing.
class FocusInterceptor final : public QObject {
public:
    FocusInterceptor(QObject& parent, Function<void()> on_focus)
        : QObject(&parent)
        , m_on_focus(move(on_focus))
    {
    }

private:
    virtual bool eventFilter(QObject*, QEvent*) override;
    Function<void()> m_on_focus;
};

// FlameBird: the address field opens as a box in the middle of the page, as in Arc and Zen, drawn like a chat's
// composer: a large field that grows with what is typed, with a send button. What is typed can go to a page or a
// search, or find an open tab, a bookmark or a page from the history. Below the field, an answer in Markdown can show,
// for when the box can ask an assistant.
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

    // An answer to show under the field, written in Markdown. Empty hides it.
    void set_response_markdown(QString const&);

private:
    enum class Kind : u8 {
        Go,
        Search,
        SearchAll,
        Suggestion,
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
        // A search's query, and the engines it goes to.
        QString query;
        Vector<WebView::SearchEngine> engines;
    };

    virtual bool eventFilter(QObject*, QEvent*) override;
    virtual void paintEvent(QPaintEvent*) override;
    virtual void mousePressEvent(QMouseEvent*) override;
    virtual void mouseMoveEvent(QMouseEvent*) override;

    void update_rows();
    // The engines the box searches with, which can be several at once, and what they suggest.
    Vector<WebView::SearchEngine> selected_engines() const;
    void set_selected_engines(Vector<String> const& names);
    void update_engine_chips();
    Vector<QToolButton*> engine_chips() const;
    bool filter_engine_chip_event(QToolButton&, QEvent*);
    void fill_engine_menu();
    void fetch_suggestions();
    void cancel_suggestion_fetches();
    bool fetches_suggestions() const;
    void update_send_button();
    void place();
    void activate(size_t index);
    int row_at(QPoint) const;
    QRect composer_rect() const;
    QRect response_rect() const;
    QRect results_rect() const;
    QRect rows_rect() const;
    int input_height() const;
    QString input_text() const;

    BrowserWindow& m_window;
    QPlainTextEdit* m_input { nullptr };
    QToolButton* m_send_button { nullptr };
    QTextBrowser* m_response { nullptr };
    QWidget* m_engine_row { nullptr };
    QHBoxLayout* m_engine_row_layout { nullptr };
    QToolButton* m_engine_menu_button { nullptr };
    QMenu* m_engine_menu { nullptr };
    QPointer<QToolButton> m_pressed_engine_chip;
    QPoint m_engine_chip_press_position;
    bool m_engine_chip_is_dragged { false };
    QTimer* m_suggestion_timer { nullptr };
    Vector<Function<void()>> m_suggestion_cancels;
    QString m_suggestions_query;
    // Each suggestion, in the order it first came, with the engines that made it.
    Vector<std::pair<QString, Vector<WebView::SearchEngine>>> m_suggestions;
    QPointer<Tab> m_tab;
    OpensNewTab m_opens_new_tab { OpensNewTab::No };
    QPointer<WebContentView> m_floating_view;
    Vector<Row> m_rows;
    size_t m_selected { 0 };
    QVariantAnimation* m_open_animation { nullptr };
    qreal m_open_progress { 1 };
};

}
