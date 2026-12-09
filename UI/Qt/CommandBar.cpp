/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <LibURL/Parser.h>
#include <LibWebView/HistoryStore.h>
#include <LibWebView/Omnibox.h>
#include <LibWebView/URL.h>
#include <UI/Qt/Application.h>
#include <UI/Qt/BookmarkStore.h>
#include <UI/Qt/BrowserWindow.h>
#include <UI/Qt/ChromeStyle.h>
#include <UI/Qt/CommandBar.h>
#include <UI/Qt/Icon.h>
#include <UI/Qt/Motion.h>
#include <UI/Qt/StringUtils.h>
#include <UI/Qt/SystemAppearance.h>
#include <UI/Qt/Tab.h>
#include <UI/Qt/Theme.h>
#include <UI/Qt/WebContentView.h>

#include <QApplication>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QUrl>
#include <QVariantAnimation>

namespace Ladybird {

static constexpr int BAR_WIDTH = 680;
static constexpr int INPUT_HEIGHT = 52;
static constexpr int ROW_HEIGHT = 40;
static constexpr int MAX_ROWS = 8;
static constexpr int PADDING = 8;
static constexpr qreal RADIUS = 14;

bool PressInterceptor::eventFilter(QObject*, QEvent* event)
{
    if (event->type() != QEvent::MouseButtonPress || static_cast<QMouseEvent*>(event)->button() != Qt::LeftButton)
        return false;
    return m_on_press && m_on_press();
}

CommandBar::CommandBar(BrowserWindow& window, QWidget& parent)
    : QWidget(&parent)
    , m_window(window)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    hide();

    m_input = new QLineEdit(this);
    m_input->setFrame(false);
    m_input->setPlaceholderText("Search or enter an address");
    auto font = ChromeStyle::chrome_title_font();
    font.setPointSizeF(font.pointSizeF() * 1.35);
    m_input->setFont(font);
    m_input->setStyleSheet("QLineEdit { background: transparent; border: none; }");
    m_input->installEventFilter(this);
    connect(m_input, &QLineEdit::textEdited, this, [this] {
        m_selected = 0;
        update_rows();
    });

    m_open_animation = new QVariantAnimation(this);
    m_open_animation->setStartValue(0.0);
    m_open_animation->setEndValue(1.0);
    m_open_animation->setDuration(Motion::BASE);
    m_open_animation->setEasingCurve(Motion::enter_easing());
    connect(m_open_animation, &QVariantAnimation::valueChanged, this, [this](QVariant const& value) {
        m_open_progress = value.toReal();
        place();
        update();
    });
}

void CommandBar::open(Tab& tab, OpensNewTab opens_new_tab)
{
    m_tab = &tab;
    m_opens_new_tab = opens_new_tab;
    auto url = tab.url();
    auto is_new_tab_page = url == Application::settings().new_tab_page_url() || url.serialize() == "about:blank"sv;
    m_input->setText(is_new_tab_page || opens_new_tab == OpensNewTab::Yes ? QString {} : qstring_from_ak_string(url.serialize()));
    m_input->selectAll();
    m_selected = 0;
    update_rows();

    // The page paints itself while the box is over it, so that the box shows above it.
    auto* view = tab.is_loaded() ? &tab.view() : nullptr;
    if (m_floating_view != view) {
        if (m_floating_view)
            m_floating_view->remove_floating_surface(*this);
        if (view)
            view->add_floating_surface(*this);
        m_floating_view = view;
    }

    m_open_progress = SystemAppearance::prefers_reduced_motion() ? 1.0 : 0.0;
    place();
    show();
    raise();
    m_input->setFocus(Qt::ShortcutFocusReason);
    if (m_open_progress < 1.0)
        m_open_animation->start();
}

void CommandBar::close_bar()
{
    if (!isVisible())
        return;
    m_open_animation->stop();
    hide();
    if (m_floating_view) {
        m_floating_view->remove_floating_surface(*this);
        m_floating_view = nullptr;
    }
    if (m_tab && m_tab->is_loaded())
        m_tab->view().setFocus();
}

QRect CommandBar::rows_rect() const
{
    return { PADDING, PADDING + INPUT_HEIGHT, width() - (2 * PADDING), static_cast<int>(m_rows.size()) * ROW_HEIGHT };
}

void CommandBar::place()
{
    auto* parent = parentWidget();
    if (!parent)
        return;
    auto width = min(BAR_WIDTH, parent->width() - 48);
    auto height = PADDING + INPUT_HEIGHT + (static_cast<int>(m_rows.size()) * ROW_HEIGHT) + (m_rows.is_empty() ? 0 : PADDING);
    // The field sits right in the middle of the window, and the results drop below it. It drops a little into place as
    // it opens. Only a window too short for the results moves it up.
    auto top = (parent->height() / 2) - (INPUT_HEIGHT / 2) - PADDING;
    top = max(8, min(top, parent->height() - height - 8));
    top -= qRound((1 - m_open_progress) * 12);
    setGeometry((parent->width() - width) / 2, top, width, height);
    m_input->setGeometry(PADDING + 40, PADDING, width - (2 * PADDING) - 48, INPUT_HEIGHT);
}

static bool contains_text(QString const& haystack, QString const& needle)
{
    return !needle.isEmpty() && haystack.contains(needle, Qt::CaseInsensitive);
}

void CommandBar::update_rows()
{
    m_rows.clear();
    auto text = m_input->text().trimmed();
    auto input = ak_string_from_qstring(text);
    auto palette = Theme::chrome_palette(*this);
    auto const& engine = Application::settings().search_engine_settings().engine;

    if (!text.isEmpty()) {
        auto looks_like_url = WebView::location_looks_like_url(input);
        auto kind = looks_like_url ? WebView::OmniboxDestinationKind::URL : WebView::OmniboxDestinationKind::Search;
        if (auto url = WebView::url_for_omnibox_destination(input, kind, engine, WebView::AppendTLD::No); url.has_value()) {
            if (looks_like_url)
                m_rows.append({ Kind::Go, text, "Open", create_chrome_icon(ChromeIcon::Globe, palette), *url, {} });
            else
                m_rows.append({ Kind::Search, text, engine.has_value() ? qformatted("Search with {}", engine->name) : QStringLiteral("Search"), create_chrome_icon(ChromeIcon::Search, palette), *url, {} });
        }


        // Open tabs whose title or address matches.
        for (int index = 0; index < m_window.tab_count() && m_rows.size() < MAX_ROWS; ++index) {
            auto* tab = m_window.tab_at(index);
            if (!tab || (tab == m_tab && m_opens_new_tab == OpensNewTab::No))
                continue;
            auto address = qstring_from_ak_string(tab->url().serialize());
            if (contains_text(tab->title(), text) || contains_text(address, text))
                m_rows.append({ Kind::SwitchToTab, tab->title().isEmpty() ? address : tab->title(), "Switch to tab", tab->tab_icon(), tab->url(), tab });
        }

        // Bookmarks whose title or address matches.
        Function<void(Vector<BookmarkItem> const&)> add_bookmarks = [&](Vector<BookmarkItem> const& items) {
            for (auto const& item : items) {
                if (m_rows.size() >= MAX_ROWS)
                    return;
                if (item.is_folder()) {
                    add_bookmarks(item.folder().children);
                    continue;
                }
                auto const& bookmark = item.bookmark();
                auto address = qstring_from_ak_string(bookmark.url.serialize());
                auto title = qstring_from_ak_string(bookmark.title.value_or({}));
                if (contains_text(title, text) || contains_text(address, text))
                    m_rows.append({ Kind::Bookmark, title.isEmpty() ? address : title, "Bookmark", create_chrome_icon(ChromeIcon::Star, palette), bookmark.url, {} });
            }
        };
        add_bookmarks(Application::bookmark_store().root_items());

        // Pages from the history.
        if (!m_window.tab_count() || m_window.is_private() == WebView::IsPrivate::No) {
            for (auto const& entry : Application::history_store().autocomplete_entries(input, MAX_ROWS)) {
                if (m_rows.size() >= MAX_ROWS)
                    break;
                auto url = URL::Parser::basic_parse(entry.url);
                if (!url.has_value())
                    continue;
                auto icon = entry.favicon_png.has_value() ? favicon_from_png(entry.favicon_png->bytes(), 16) : create_chrome_icon(ChromeIcon::Globe, palette);
                auto title = entry.title.has_value() ? qstring_from_ak_string(*entry.title) : qstring_from_ak_string(entry.url);
                m_rows.append({ Kind::History, title, qstring_from_ak_string(entry.url), icon, url.release_value(), {} });
            }
        }
    }

    if (m_selected >= m_rows.size())
        m_selected = 0;
    place();
    update();
}

void CommandBar::activate(size_t index)
{
    if (index >= m_rows.size())
        return;
    auto row = m_rows[index];
    auto tab = m_tab;
    close_bar();

    if (row.kind == Kind::SwitchToTab) {
        if (row.tab)
            m_window.tab_widget().set_current_tab(row.tab);
        return;
    }
    if (m_opens_new_tab == OpensNewTab::Yes) {
        // Only now, with somewhere to go, is the new tab opened.
        auto& new_tab = m_window.new_tab_from_url(row.url, Web::HTML::ActivateTab::Yes, BrowserWindow::TabLocation::end());
        if (new_tab.is_loaded())
            new_tab.view().setFocus();
        return;
    }
    if (!tab)
        return;

    auto input = ak_string_from_qstring(row.kind == Kind::Go || row.kind == Kind::Search ? row.title : QString {});
    switch (row.kind) {
    case Kind::Go:
        tab->navigate_from_command_bar(input, row.url, WebView::OmniboxDestinationKind::URL);
        break;
    case Kind::Search:
        tab->navigate_from_command_bar(input, row.url, WebView::OmniboxDestinationKind::Search);
        break;
    default:
        tab->navigate(row.url);
        break;
    }
}

int CommandBar::row_at(QPoint position) const
{
    auto rect = rows_rect();
    if (!rect.contains(position))
        return -1;
    auto row = (position.y() - rect.top()) / ROW_HEIGHT;
    return row < static_cast<int>(m_rows.size()) ? row : -1;
}

bool CommandBar::eventFilter(QObject* object, QEvent* event)
{
    if (object != m_input)
        return false;
    if (event->type() == QEvent::FocusOut) {
        // A click on the box's own rows keeps it open.
        auto reason = static_cast<QFocusEvent*>(event)->reason();
        if (reason != Qt::PopupFocusReason && !underMouse())
            QTimer::singleShot(0, this, [this] {
                if (!m_input->hasFocus())
                    close_bar();
            });
        return false;
    }
    if (event->type() != QEvent::KeyPress)
        return false;

    auto const& key_event = static_cast<QKeyEvent const&>(*event);
    switch (key_event.key()) {
    case Qt::Key_Escape:
        close_bar();
        return true;
    case Qt::Key_Down:
        if (!m_rows.is_empty())
            m_selected = (m_selected + 1) % m_rows.size();
        update();
        return true;
    case Qt::Key_Up:
        if (!m_rows.is_empty())
            m_selected = (m_selected + m_rows.size() - 1) % m_rows.size();
        update();
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        activate(m_selected);
        return true;
    default:
        return false;
    }
}

void CommandBar::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    auto const& panel = Theme::panel();
    auto const& chrome = Theme::chrome(*this);

    // The box is a card, with a soft shadow of a few rings around it.
    auto card = QRectF(rect()).adjusted(3, 3, -3, -3);
    for (int ring = 3; ring >= 1; --ring) {
        QColor shadow(0, 0, 0, 22 / ring);
        painter.setPen(Qt::NoPen);
        painter.setBrush(shadow);
        painter.drawRoundedRect(card.adjusted(-ring, -ring + 1, ring, ring + 1), RADIUS + ring, RADIUS + ring);
    }
    painter.setPen(QPen(panel.edge, 1));
    painter.setBrush(panel.surface);
    painter.drawRoundedRect(card, RADIUS, RADIUS);

    // A magnifier before the field.
    auto glass_center = QPointF(PADDING + 22, PADDING + (INPUT_HEIGHT / 2.0) - 2);
    painter.setPen(QPen(panel.muted, 2, Qt::SolidLine, Qt::RoundCap));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(glass_center, 7, 7);
    painter.drawLine(glass_center + QPointF(5, 5), glass_center + QPointF(10, 10));

    if (m_rows.is_empty())
        return;
    painter.setPen(QPen(panel.separator_soft, 1));
    painter.drawLine(QPointF(PADDING, PADDING + INPUT_HEIGHT - 0.5), QPointF(width() - PADDING, PADDING + INPUT_HEIGHT - 0.5));

    auto title_font = ChromeStyle::chrome_title_font();
    QFontMetrics metrics(title_font);
    auto rows = rows_rect();
    for (size_t index = 0; index < m_rows.size(); ++index) {
        auto const& row = m_rows[index];
        QRect row_rect { rows.left(), rows.top() + (static_cast<int>(index) * ROW_HEIGHT), rows.width(), ROW_HEIGHT };
        if (index == m_selected) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(chrome.hover);
            painter.drawRoundedRect(QRectF(row_rect).adjusted(0, 2, 0, -2), 8, 8);
        }
        QRect icon_rect { row_rect.left() + 14, row_rect.center().y() - 8, 16, 16 };
        row.icon.paint(&painter, icon_rect);

        painter.setFont(title_font);
        auto detail_width = metrics.horizontalAdvance(row.detail) + 12;
        QRect detail_rect { row_rect.right() - detail_width - 10, row_rect.top(), detail_width, row_rect.height() };
        QRect title_rect { icon_rect.right() + 12, row_rect.top(), detail_rect.left() - icon_rect.right() - 20, row_rect.height() };
        painter.setPen(panel.text);
        auto const& title = row.title;
        painter.drawText(title_rect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, metrics.elidedText(title, Qt::ElideRight, title_rect.width()));
        painter.setPen(index == m_selected ? Theme::accent() : panel.muted);
        painter.drawText(detail_rect, Qt::AlignRight | Qt::AlignVCenter | Qt::TextSingleLine, row.detail);
    }
}

void CommandBar::mousePressEvent(QMouseEvent* event)
{
    if (auto row = row_at(event->pos()); row >= 0 && event->button() == Qt::LeftButton) {
        activate(static_cast<size_t>(row));
        return;
    }
    m_input->setFocus();
}

void CommandBar::mouseMoveEvent(QMouseEvent* event)
{
    if (auto row = row_at(event->pos()); row >= 0 && static_cast<size_t>(row) != m_selected) {
        m_selected = static_cast<size_t>(row);
        update();
    }
}

}
