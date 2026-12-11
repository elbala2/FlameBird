/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <LibURL/Parser.h>
#include <LibWebView/Autocomplete.h>
#include <LibWebView/HistoryStore.h>
#include <LibWebView/Omnibox.h>
#include <LibWebView/URL.h>
#include <UI/Qt/Application.h>
#include <UI/Qt/BookmarkStore.h>
#include <UI/Qt/BrowserWindow.h>
#include <UI/Qt/ChromeStyle.h>
#include <UI/Qt/FlameBird/CommandBar.h>
#include <UI/Qt/Icon.h>
#include <UI/Qt/Motion.h>
#include <UI/Qt/StringUtils.h>
#include <UI/Qt/SystemAppearance.h>
#include <UI/Qt/Tab.h>
#include <UI/Qt/Theme.h>
#include <UI/Qt/WebContentView.h>

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QMenu>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QTextBrowser>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVariantAnimation>

namespace Ladybird {

static constexpr int BAR_WIDTH = 720;
static constexpr int SHADOW_ROOM = 8;
// The composer: the field over a row with the hint and the send button.
static constexpr int COMPOSER_RADIUS = 26;
static constexpr int COMPOSER_TOP_PADDING = 16;
static constexpr int COMPOSER_SIDE_PADDING = 22;
static constexpr int COMPOSER_FOOTER_HEIGHT = 46;
static constexpr int SEND_BUTTON_SIDE = 34;
static constexpr int MAX_INPUT_LINES = 6;
// The cards below it: an answer, and the results.
static constexpr int CARD_GAP = 10;
static constexpr int CARD_RADIUS = 18;
static constexpr int CARD_PADDING = 8;
static constexpr int MAX_RESPONSE_HEIGHT = 280;
static constexpr int ROW_HEIGHT = 40;
static constexpr int MAX_ROWS = 10;
static constexpr size_t MAX_SUGGESTION_ROWS = 5;
static constexpr int ENGINE_CHIP_HEIGHT = 20;
static constexpr char const* ENGINE_CHIP_NAME_PROPERTY = "flamebird_engine_name";

bool PressInterceptor::eventFilter(QObject*, QEvent* event)
{
    if (event->type() != QEvent::MouseButtonPress || static_cast<QMouseEvent*>(event)->button() != Qt::LeftButton)
        return false;
    return m_on_press && m_on_press();
}

bool FocusInterceptor::eventFilter(QObject*, QEvent* event)
{
    if (event->type() != QEvent::FocusIn)
        return false;
    auto reason = static_cast<QFocusEvent*>(event)->reason();
    if (reason == Qt::ActiveWindowFocusReason || reason == Qt::PopupFocusReason)
        return false;
    if (m_on_focus) {
        // NB: The focus moves on to the box once this event is done with.
        QTimer::singleShot(0, this, [this] {
            if (m_on_focus)
                m_on_focus();
        });
    }
    return false;
}

// An arrow pointing up, as on a chat's send button.
static QIcon send_icon(QColor const& color, qreal device_pixel_ratio)
{
    constexpr int side = 18;
    QPixmap pixmap(QSize(side, side) * device_pixel_ratio);
    pixmap.setDevicePixelRatio(device_pixel_ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(color, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawLine(QPointF(side / 2.0, side - 3.5), QPointF(side / 2.0, 3.5));
    QPainterPath head;
    head.moveTo(3.5, 8.5);
    head.lineTo(side / 2.0, 3.5);
    head.lineTo(side - 3.5, 8.5);
    painter.drawPath(head);
    return QIcon(pixmap);
}

CommandBar::CommandBar(BrowserWindow& window, QWidget& parent)
    : QWidget(&parent)
    , m_window(window)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    hide();

    m_input = new QPlainTextEdit(this);
    m_input->setFrameShape(QFrame::NoFrame);
    m_input->setPlaceholderText("Search, enter an address, or ask anything");
    m_input->setTabChangesFocus(true);
    m_input->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_input->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    m_input->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_input->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_input->document()->setDocumentMargin(0);
    auto font = ChromeStyle::chrome_title_font();
    font.setPointSizeF(font.pointSizeF() * 1.3);
    m_input->setFont(font);
    m_input->setStyleSheet("QPlainTextEdit { background: transparent; border: none; padding: 0; }");
    m_input->installEventFilter(this);
    connect(m_input, &QPlainTextEdit::textChanged, this, [this] {
        m_selected = 0;
        update_rows();
        m_suggestion_timer->start();
    });

    // The engines that the box searches with, as chips at the foot of the composer, and a button with every
    // engine to choose more. Several can be chosen at once: each gets a row to search with it, and all of them
    // suggest searches.
    m_suggestion_timer = new QTimer(this);
    m_suggestion_timer->setSingleShot(true);
    m_suggestion_timer->setInterval(160);
    connect(m_suggestion_timer, &QTimer::timeout, this, [this] { fetch_suggestions(); });
    m_engine_row = new QWidget(this);
    m_engine_row_layout = new QHBoxLayout(m_engine_row);
    m_engine_row_layout->setContentsMargins(0, 0, 0, 0);
    m_engine_row_layout->setSpacing(4);
    m_engine_menu_button = new QToolButton(m_engine_row);
    m_engine_menu_button->setText(QStringLiteral("+"));
    m_engine_menu_button->setToolTip("Choose the search engines");
    m_engine_menu_button->setAccessibleName("Choose the search engines");
    m_engine_menu_button->setCursor(Qt::PointingHandCursor);
    m_engine_menu_button->setFocusPolicy(Qt::NoFocus);
    m_engine_menu_button->setFixedSize(ENGINE_CHIP_HEIGHT, ENGINE_CHIP_HEIGHT);
    m_engine_menu_button->setPopupMode(QToolButton::InstantPopup);
    m_engine_menu = new QMenu(m_engine_menu_button);
    m_engine_menu_button->setMenu(m_engine_menu);
    connect(m_engine_menu, &QMenu::aboutToShow, this, [this] { fill_engine_menu(); });
    // NB: The menu stays open while engines are ticked, so that several can be chosen in one go.
    m_engine_menu->installEventFilter(this);
    m_engine_row_layout->addWidget(m_engine_menu_button);
    m_engine_row_layout->addStretch(1);

    m_send_button = new QToolButton(this);
    m_send_button->setFixedSize(SEND_BUTTON_SIDE, SEND_BUTTON_SIDE);
    m_send_button->setIconSize({ 18, 18 });
    m_send_button->setCursor(Qt::PointingHandCursor);
    m_send_button->setFocusPolicy(Qt::NoFocus);
    m_send_button->setToolTip("Go  ⏎   ·   ⇧⏎ new line");
    m_send_button->setAccessibleName("Go");
    connect(m_send_button, &QToolButton::clicked, this, [this] { activate(m_selected); });

    // NB: Links in an answer open in the tab the box is over.
    m_response = new QTextBrowser(this);
    m_response->setFrameShape(QFrame::NoFrame);
    m_response->setOpenLinks(false);
    m_response->setStyleSheet("QTextBrowser { background: transparent; border: none; }");
    m_response->document()->setDocumentMargin(4);
    m_response->hide();
    connect(m_response, &QTextBrowser::anchorClicked, this, [this](QUrl const& link) {
        auto url = URL::Parser::basic_parse(ak_string_from_qstring(link.toString()));
        auto tab = m_tab;
        close_bar();
        if (url.has_value() && tab)
            tab->navigate(*url);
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

QString CommandBar::input_text() const
{
    auto text = m_input->toPlainText();
    text.replace(QChar::LineSeparator, QLatin1Char('\n'));
    text.replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
    return text;
}

void CommandBar::open(Tab& tab, OpensNewTab opens_new_tab)
{
    m_tab = &tab;
    m_opens_new_tab = opens_new_tab;
    auto url = tab.url();
    auto is_new_tab_page = url == Application::settings().new_tab_page_url() || url.serialize() == "about:blank"sv;
    m_response->clear();
    m_response->hide();
    {
        QSignalBlocker blocker(m_input);
        m_input->setPlainText(is_new_tab_page || opens_new_tab == OpensNewTab::Yes ? QString {} : qstring_from_ak_string(url.serialize()));
    }
    m_input->selectAll();
    m_selected = 0;
    m_suggestions.clear();
    m_suggestions_query = {};
    update_engine_chips();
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
    m_suggestion_timer->stop();
    cancel_suggestion_fetches();
    hide();
    if (m_floating_view) {
        m_floating_view->remove_floating_surface(*this);
        m_floating_view = nullptr;
    }
    if (m_tab && m_tab->is_loaded())
        m_tab->view().setFocus();
}

void CommandBar::set_response_markdown(QString const& markdown)
{
    if (markdown.trimmed().isEmpty()) {
        m_response->clear();
        m_response->hide();
    } else {
        m_response->setMarkdown(markdown);
        m_response->show();
    }
    place();
    update();
}

int CommandBar::input_height() const
{
    auto line_height = QFontMetrics(m_input->font()).lineSpacing();
    auto lines = static_cast<int>(m_input->document()->documentLayout()->documentSize().height());
    lines = clamp(lines, 1, MAX_INPUT_LINES);
    return (lines * line_height) + 6;
}

QRect CommandBar::composer_rect() const
{
    auto height = COMPOSER_TOP_PADDING + input_height() + COMPOSER_FOOTER_HEIGHT;
    return { SHADOW_ROOM, SHADOW_ROOM, width() - (2 * SHADOW_ROOM), height };
}

QRect CommandBar::response_rect() const
{
    auto composer = composer_rect();
    if (!m_response->isVisible() && m_response->document()->isEmpty())
        return { composer.left(), composer.bottom() + 1, composer.width(), 0 };
    auto content = static_cast<int>(m_response->document()->size().height()) + (2 * CARD_PADDING) + 8;
    return { composer.left(), composer.bottom() + 1 + CARD_GAP, composer.width(), min(content, MAX_RESPONSE_HEIGHT) };
}

QRect CommandBar::results_rect() const
{
    auto above = response_rect();
    if (m_rows.is_empty())
        return { above.left(), above.bottom() + 1, above.width(), 0 };
    auto height = (2 * CARD_PADDING) + (static_cast<int>(m_rows.size()) * ROW_HEIGHT);
    return { above.left(), above.bottom() + 1 + CARD_GAP, above.width(), height };
}

QRect CommandBar::rows_rect() const
{
    auto results = results_rect();
    return { results.left() + CARD_PADDING, results.top() + CARD_PADDING, results.width() - (2 * CARD_PADDING), static_cast<int>(m_rows.size()) * ROW_HEIGHT };
}

void CommandBar::place()
{
    auto* parent = parentWidget();
    if (!parent)
        return;
    auto width = min(BAR_WIDTH, parent->width() - 48);
    // NB: The geometry depends on the width, which is set first.
    resize(width, height());
    m_input->document()->setTextWidth(width - (2 * SHADOW_ROOM) - (2 * COMPOSER_SIDE_PADDING));
    auto results = results_rect();
    auto height = results.bottom() + 1 + SHADOW_ROOM;

    // The field sits a little above the middle of the window, and what is below it drops under it. It drops a little
    // into place as it opens. Only a window too short for all of it moves it up.
    auto single_line_composer = COMPOSER_TOP_PADDING + QFontMetrics(m_input->font()).lineSpacing() + 6 + COMPOSER_FOOTER_HEIGHT;
    auto top = (parent->height() * 2 / 5) - (single_line_composer / 2) - SHADOW_ROOM;
    top = max(8, min(top, parent->height() - height - 8));
    top -= qRound((1 - m_open_progress) * 12);
    setGeometry((parent->width() - width) / 2, top, width, height);

    auto composer = composer_rect();
    m_input->setGeometry(composer.left() + COMPOSER_SIDE_PADDING, composer.top() + COMPOSER_TOP_PADDING, composer.width() - (2 * COMPOSER_SIDE_PADDING), input_height());
    m_send_button->move(composer.right() - 10 - SEND_BUTTON_SIDE, composer.bottom() - 10 - SEND_BUTTON_SIDE);
    auto engine_row_left = composer.left() + COMPOSER_SIDE_PADDING - 6;
    // The chips sit as far from the composer's foot as the send button does.
    auto footer_bottom = m_send_button->y() + SEND_BUTTON_SIDE;
    m_engine_row->setGeometry(engine_row_left, footer_bottom - ENGINE_CHIP_HEIGHT, m_send_button->x() - engine_row_left - 12, ENGINE_CHIP_HEIGHT);
    auto response = response_rect();
    m_response->setGeometry(response.adjusted(CARD_PADDING + 6, CARD_PADDING, -CARD_PADDING - 6, -CARD_PADDING));
}

void CommandBar::update_send_button()
{
    auto const& panel = Theme::panel();
    auto has_text = !input_text().trimmed().isEmpty() && !m_rows.is_empty();
    m_send_button->setEnabled(has_text);
    auto accent = Theme::accent();
    auto background = has_text ? accent : panel.control;
    auto foreground = has_text ? QColor(Qt::white) : panel.muted;
    m_send_button->setIcon(send_icon(foreground, devicePixelRatioF()));
    m_send_button->setStyleSheet(QStringLiteral("QToolButton { border: none; border-radius: %1px; background: %2; } QToolButton:hover { background: %3; }")
            .arg(SEND_BUTTON_SIDE / 2)
            .arg(background.name(QColor::HexArgb), (has_text ? accent.lighter(112) : panel.pressed).name(QColor::HexArgb)));
}

static bool contains_text(QString const& haystack, QString const& needle)
{
    return !needle.isEmpty() && haystack.contains(needle, Qt::CaseInsensitive);
}

void CommandBar::update_rows()
{
    m_rows.clear();
    auto text = input_text().simplified();
    auto input = ak_string_from_qstring(text);
    auto palette = Theme::chrome_palette(*this);
    auto const& engine = Application::settings().search_engine_settings().engine;

    if (!text.isEmpty()) {
        auto looks_like_url = WebView::location_looks_like_url(input);
        auto engines = selected_engines();
        auto search_url = [&](QString const& query, WebView::SearchEngine const& search_engine) {
            return WebView::url_for_omnibox_destination(ak_string_from_qstring(query), WebView::OmniboxDestinationKind::Search, search_engine, WebView::AppendTLD::No);
        };
        if (looks_like_url || engines.is_empty()) {
            auto kind = looks_like_url ? WebView::OmniboxDestinationKind::URL : WebView::OmniboxDestinationKind::Search;
            if (auto url = WebView::url_for_omnibox_destination(input, kind, engine, WebView::AppendTLD::No); url.has_value()) {
                if (looks_like_url)
                    m_rows.append({ Kind::Go, text, "Open", create_chrome_icon(ChromeIcon::Globe, palette), *url, {}, {}, {} });
                else
                    m_rows.append({ Kind::Search, text, engine.has_value() ? qformatted("Search with {}", engine->name) : QStringLiteral("Search"), create_chrome_icon(ChromeIcon::Search, palette), *url, {}, text, {} });
            }
        }
        if (!looks_like_url) {
            // A row to search with each chosen engine, and one to search with all of them at once.
            for (auto const& search_engine : engines) {
                if (auto url = search_url(text, search_engine); url.has_value())
                    m_rows.append({ Kind::Search, text, qformatted("Search with {}", search_engine.name), create_chrome_icon(ChromeIcon::Search, palette), *url, {}, text, { search_engine } });
            }
            if (engines.size() > 1) {
                if (auto url = search_url(text, engines.first()); url.has_value())
                    m_rows.append({ Kind::SearchAll, text, qformatted("Search with all {}", engines.size()), create_chrome_icon(ChromeIcon::Search, palette), *url, {}, text, engines });
            }
        }

        // What the engines suggest for it, each once, with the engines that suggest it.
        if (m_suggestions_query == text) {
            size_t added = 0;
            for (auto const& [suggestion, suggesting_engines] : m_suggestions) {
                if (added >= MAX_SUGGESTION_ROWS || m_rows.size() >= MAX_ROWS)
                    break;
                if (suggestion.compare(text, Qt::CaseInsensitive) == 0 || suggesting_engines.is_empty())
                    continue;
                auto url = search_url(suggestion, suggesting_engines.first());
                if (!url.has_value())
                    continue;
                QStringList names;
                for (auto const& suggesting_engine : suggesting_engines)
                    names.append(qstring_from_ak_string(suggesting_engine.name));
                m_rows.append({ Kind::Suggestion, suggestion, names.join(QStringLiteral(" · ")), create_chrome_icon(ChromeIcon::Search, palette), *url, {}, suggestion, suggesting_engines });
                ++added;
            }
        }


        // Open tabs whose title or address matches.
        for (int index = 0; index < m_window.tab_count() && m_rows.size() < MAX_ROWS; ++index) {
            auto* tab = m_window.tab_at(index);
            if (!tab || (tab == m_tab && m_opens_new_tab == OpensNewTab::No))
                continue;
            auto address = qstring_from_ak_string(tab->url().serialize());
            if (contains_text(tab->title(), text) || contains_text(address, text))
                m_rows.append({ Kind::SwitchToTab, tab->title().isEmpty() ? address : tab->title(), "Switch to tab", tab->tab_icon(), tab->url(), tab, {}, {} });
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
                    m_rows.append({ Kind::Bookmark, title.isEmpty() ? address : title, "Bookmark", create_chrome_icon(ChromeIcon::Star, palette), bookmark.url, {}, {}, {} });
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
                m_rows.append({ Kind::History, title, qstring_from_ak_string(entry.url), icon, url.release_value(), {}, {}, {} });
            }
        }
    }

    if (m_selected >= m_rows.size())
        m_selected = 0;
    update_send_button();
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

    // Searching with all the chosen engines opens the other engines' results in tabs of their own, after this one.
    if (row.kind == Kind::SearchAll) {
        for (size_t engine_index = 1; engine_index < row.engines.size(); ++engine_index) {
            auto url = WebView::url_for_omnibox_destination(ak_string_from_qstring(row.query), WebView::OmniboxDestinationKind::Search, row.engines[engine_index], WebView::AppendTLD::No);
            if (url.has_value())
                m_window.new_tab_from_url(*url, Web::HTML::ActivateTab::No, BrowserWindow::TabLocation::end());
        }
    }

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

    auto is_search = row.kind == Kind::Search || row.kind == Kind::SearchAll || row.kind == Kind::Suggestion;
    auto input = ak_string_from_qstring(row.kind == Kind::Go || is_search ? row.title : QString {});
    switch (row.kind) {
    case Kind::Go:
        tab->navigate_from_command_bar(input, row.url, WebView::OmniboxDestinationKind::URL);
        break;
    case Kind::Search:
    case Kind::SearchAll:
    case Kind::Suggestion:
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

static Vector<String> engine_names(Vector<WebView::SearchEngine> const& engines)
{
    Vector<String> names;
    for (auto const& engine : engines)
        names.append(engine.name);
    return names;
}

// The chips of the chosen engines, in the order they are in the row.
Vector<QToolButton*> CommandBar::engine_chips() const
{
    Vector<QToolButton*> chips;
    for (int index = 0; index < m_engine_row_layout->count(); ++index) {
        if (auto* chip = qobject_cast<QToolButton*>(m_engine_row_layout->itemAt(index)->widget()); chip && chip->property(ENGINE_CHIP_NAME_PROPERTY).isValid())
            chips.append(chip);
    }
    return chips;
}

// A chip that is dragged along the row moves between the others as it goes, and the order is kept once it is let go.
bool CommandBar::filter_engine_chip_event(QToolButton& chip, QEvent* event)
{
    switch (event->type()) {
    case QEvent::MouseButtonPress: {
        auto const& mouse_event = static_cast<QMouseEvent const&>(*event);
        if (mouse_event.button() == Qt::LeftButton) {
            m_pressed_engine_chip = &chip;
            m_engine_chip_press_position = mouse_event.globalPosition().toPoint();
            m_engine_chip_is_dragged = false;
        }
        return false;
    }
    case QEvent::MouseMove: {
        auto const& mouse_event = static_cast<QMouseEvent const&>(*event);
        if (m_pressed_engine_chip != &chip || !(mouse_event.buttons() & Qt::LeftButton))
            return false;
        auto chips = engine_chips();
        if (chips.size() < 2)
            return false;
        auto global_position = mouse_event.globalPosition().toPoint();
        if (!m_engine_chip_is_dragged) {
            if ((global_position - m_engine_chip_press_position).manhattanLength() < QApplication::startDragDistance())
                return true;
            m_engine_chip_is_dragged = true;
            chip.setDown(false);
            chip.setCursor(Qt::ClosedHandCursor);
        }
        // The chip goes before the first other chip whose middle the pointer has not passed.
        auto x = m_engine_row->mapFromGlobal(global_position).x();
        int destination = 0;
        for (auto* other : chips) {
            if (other == &chip)
                continue;
            if (x > other->geometry().center().x())
                ++destination;
        }
        auto current = static_cast<int>(chips.find_first_index(&chip).value_or(0));
        if (destination != current) {
            m_engine_row_layout->removeWidget(&chip);
            m_engine_row_layout->insertWidget(destination, &chip);
        }
        return true;
    }
    case QEvent::MouseButtonRelease: {
        if (m_pressed_engine_chip != &chip)
            return false;
        m_pressed_engine_chip = nullptr;
        if (!m_engine_chip_is_dragged)
            return false;
        m_engine_chip_is_dragged = false;
        chip.setDown(false);
        chip.setCursor(Qt::PointingHandCursor);
        Vector<String> names;
        for (auto* other : engine_chips())
            names.append(ak_string_from_qstring(other->property(ENGINE_CHIP_NAME_PROPERTY).toString()));
        // NB: The chips are rebuilt once this event is done with the one that was dragged.
        QTimer::singleShot(0, this, [this, names = AK::move(names)] {
            if (names != engine_names(selected_engines()))
                set_selected_engines(names);
        });
        // NB: A chip that was dragged isn't clicked.
        return true;
    }
    default:
        return false;
    }
}

bool CommandBar::eventFilter(QObject* object, QEvent* event)
{
    if (auto* chip = qobject_cast<QToolButton*>(object); chip && chip->property(ENGINE_CHIP_NAME_PROPERTY).isValid())
        return filter_engine_chip_event(*chip, event);
    if (object == m_engine_menu) {
        if (event->type() == QEvent::MouseButtonRelease) {
            auto* action = m_engine_menu->actionAt(static_cast<QMouseEvent*>(event)->position().toPoint());
            if (action && action->isCheckable() && action->isEnabled()) {
                action->trigger();
                return true;
            }
        }
        return false;
    }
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
    // The shortcut that opened the box for a new tab closes it again.
    if (key_event.key() == Qt::Key_T && (key_event.modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) && !(key_event.modifiers() & Qt::ShiftModifier)) {
        close_bar();
        return true;
    }
    switch (key_event.key()) {
    case Qt::Key_Escape:
        close_bar();
        return true;
    case Qt::Key_Down:
        if (m_rows.is_empty())
            return false;
        m_selected = (m_selected + 1) % m_rows.size();
        update();
        return true;
    case Qt::Key_Up:
        if (m_rows.is_empty())
            return false;
        m_selected = (m_selected + m_rows.size() - 1) % m_rows.size();
        update();
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        // Shift and Enter starts a new line, as in a chat; Enter alone goes.
        if (key_event.modifiers() & Qt::ShiftModifier) {
            m_input->insertPlainText(QStringLiteral("\n"));
            return true;
        }
        activate(m_selected);
        return true;
    default:
        return false;
    }
}

static void paint_card(QPainter& painter, QRectF const& card, qreal radius, Theme::PanelColors const& panel)
{
    // A soft shadow of a few rings around the card.
    for (int ring = 4; ring >= 1; --ring) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 20 / ring));
        painter.drawRoundedRect(card.adjusted(-ring, -ring + 2, ring, ring + 2), radius + ring, radius + ring);
    }
    painter.setPen(QPen(panel.edge, 1));
    painter.setBrush(panel.surface);
    painter.drawRoundedRect(card, radius, radius);
}

void CommandBar::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    auto const& panel = Theme::panel();
    auto const& chrome = Theme::chrome(*this);

    // The composer: the field, then a row with what can be found here and the send button.
    auto composer = QRectF(composer_rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    paint_card(painter, composer, COMPOSER_RADIUS, panel);
    if (m_input->hasFocus()) {
        auto ring = Theme::accent();
        ring.setAlpha(110);
        painter.setPen(QPen(ring, 1.5));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(composer, COMPOSER_RADIUS, COMPOSER_RADIUS);
    }

    // An answer, when there is one.
    if (m_response->isVisible())
        paint_card(painter, QRectF(response_rect()).adjusted(0.5, 0.5, -0.5, -0.5), CARD_RADIUS, panel);

    if (m_rows.is_empty())
        return;
    paint_card(painter, QRectF(results_rect()).adjusted(0.5, 0.5, -0.5, -0.5), CARD_RADIUS, panel);

    auto title_font = ChromeStyle::chrome_title_font();
    QFontMetrics metrics(title_font);
    auto rows = rows_rect();
    for (size_t index = 0; index < m_rows.size(); ++index) {
        auto const& row = m_rows[index];
        QRect row_rect { rows.left(), rows.top() + (static_cast<int>(index) * ROW_HEIGHT), rows.width(), ROW_HEIGHT };
        if (index == m_selected) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(chrome.hover);
            painter.drawRoundedRect(QRectF(row_rect).adjusted(0, 2, 0, -2), 10, 10);
        }
        QRect icon_rect { row_rect.left() + 14, row_rect.center().y() - 8, 16, 16 };
        row.icon.paint(&painter, icon_rect);

        painter.setFont(title_font);
        auto detail_width = metrics.horizontalAdvance(row.detail) + 12;
        QRect detail_rect { row_rect.right() - detail_width - 10, row_rect.top(), detail_width, row_rect.height() };
        QRect title_rect { icon_rect.right() + 12, row_rect.top(), detail_rect.left() - icon_rect.right() - 20, row_rect.height() };
        painter.setPen(panel.text);
        painter.drawText(title_rect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, metrics.elidedText(row.title, Qt::ElideRight, title_rect.width()));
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

static bool has_engine(Vector<WebView::SearchEngine> const& engines, String const& name)
{
    return any_of(engines, [&](auto const& engine) { return engine.name == name; });
}

// FlameBird: the engines chosen for the box, or the default search engine when none is.
Vector<WebView::SearchEngine> CommandBar::selected_engines() const
{
    auto const& settings = Application::settings();
    Vector<WebView::SearchEngine> engines;
    for (auto name : settings.tab_settings().command_bar_search_engines.bytes_as_string_view().split_view(',')) {
        auto engine = settings.find_search_engine_by_name(name.trim_whitespace());
        if (engine.has_value() && !has_engine(engines, engine->name))
            engines.append(engine.release_value());
    }
    if (engines.is_empty() && settings.search_engine_settings().engine.has_value())
        engines.append(*settings.search_engine_settings().engine);
    return engines;
}

void CommandBar::set_selected_engines(Vector<String> const& names)
{
    StringBuilder builder;
    builder.join(',', names);
    auto settings = Application::settings().tab_settings();
    settings.command_bar_search_engines = builder.to_string_without_validation();
    Application::settings().set_tab_settings(settings);
    update_engine_chips();
    m_suggestions.clear();
    m_suggestions_query = {};
    update_rows();
    fetch_suggestions();
}

void CommandBar::update_engine_chips()
{
    // The chips are rebuilt, before the button that chooses more.
    while (m_engine_row_layout->count() > 2) {
        auto* item = m_engine_row_layout->takeAt(0);
        if (auto* widget = item->widget())
            widget->deleteLater();
        delete item;
    }
    auto const& panel = Theme::panel();
    auto accent = Theme::accent();
    auto chip_background = accent;
    chip_background.setAlpha(36);
    auto chip_hover = accent;
    chip_hover.setAlpha(64);
    auto chip_style = QStringLiteral("QToolButton { border: none; border-radius: %1px; padding: 0 8px; background: %2; color: %3; }"
                                     " QToolButton:hover { background: %4; }")
                          .arg(ENGINE_CHIP_HEIGHT / 2)
                          .arg(chip_background.name(QColor::HexArgb), panel.text.name(QColor::HexArgb), chip_hover.name(QColor::HexArgb));
    m_engine_menu_button->setStyleSheet(QStringLiteral("QToolButton { border: 1px dashed %1; border-radius: %2px; color: %3; font-weight: 600; }"
                                                       " QToolButton:hover { background: %4; } QToolButton::menu-indicator { image: none; width: 0; }")
            .arg(panel.separator.name(QColor::HexArgb))
            .arg(ENGINE_CHIP_HEIGHT / 2)
            .arg(panel.muted.name(QColor::HexArgb), panel.control.name(QColor::HexArgb)));

    auto engines = selected_engines();
    auto names = engine_names(engines);
    for (size_t index = 0; index < engines.size(); ++index) {
        auto name = qstring_from_ak_string(engines[index].name);
        auto* chip = new QToolButton(m_engine_row);
        chip->setText(name);
        chip->setFixedHeight(ENGINE_CHIP_HEIGHT);
        auto chip_font = chip->font();
        chip_font.setPointSizeF(chip_font.pointSizeF() * 0.88);
        chip->setFont(chip_font);
        chip->setCursor(Qt::PointingHandCursor);
        chip->setFocusPolicy(Qt::NoFocus);
        chip->setStyleSheet(chip_style);
        chip->setProperty(ENGINE_CHIP_NAME_PROPERTY, name);
        // NB: With several engines, a chip is dragged along the row to change their order.
        chip->installEventFilter(this);
        if (engines.size() > 1) {
            chip->setToolTip(qformatted("Click to stop searching with {}. Drag to change the order.", engines[index].name));
            connect(chip, &QToolButton::clicked, this, [this, names, index] {
                auto remaining = names;
                remaining.remove(index);
                set_selected_engines(remaining);
            });
        } else {
            chip->setToolTip("Searches go to this engine. Choose more with +.");
            connect(chip, &QToolButton::clicked, this, [this] { m_engine_menu_button->showMenu(); });
        }
        m_engine_row_layout->insertWidget(static_cast<int>(index), chip);
    }
}

void CommandBar::fill_engine_menu()
{
    m_engine_menu->clear();
    auto chosen = engine_names(selected_engines());
    auto add_engine = [&](WebView::SearchEngine const& engine) {
        auto* action = m_engine_menu->addAction(qstring_from_ak_string(engine.name));
        action->setCheckable(true);
        action->setChecked(chosen.contains_slow(engine.name));
        connect(action, &QAction::toggled, this, [this, name = engine.name](bool checked) {
            auto names = engine_names(selected_engines());
            if (checked && !names.contains_slow(name))
                names.append(name);
            else if (!checked && names.size() > 1)
                names.remove_all_matching([&](auto const& other) { return other == name; });
            set_selected_engines(names);
        });
    };
    m_engine_menu->addSection("Search with");
    for (auto const& engine : WebView::builtin_search_engines())
        add_engine(engine);
    if (!Application::settings().custom_search_engines().is_empty()) {
        m_engine_menu->addSeparator();
        for (auto const& engine : Application::settings().custom_search_engines())
            add_engine(engine);
    }
    // Suggestions send what is typed to the engines, so they are only fetched when asked for.
    m_engine_menu->addSeparator();
    auto* suggestions = m_engine_menu->addAction("Suggest searches as you type");
    suggestions->setCheckable(true);
    suggestions->setChecked(Application::settings().search_engine_settings().suggestions);
    suggestions->setEnabled(m_window.is_private() == WebView::IsPrivate::No);
    connect(suggestions, &QAction::toggled, this, [this](bool checked) {
        auto settings = Application::settings().search_engine_settings();
        settings.suggestions = checked;
        Application::settings().set_search_engine_settings(settings);
        m_suggestions.clear();
        m_suggestions_query = {};
        update_rows();
        fetch_suggestions();
    });
}

bool CommandBar::fetches_suggestions() const
{
    return Application::settings().search_engine_settings().suggestions && m_window.is_private() == WebView::IsPrivate::No;
}

void CommandBar::cancel_suggestion_fetches()
{
    for (auto& cancel : m_suggestion_cancels) {
        if (cancel)
            cancel();
    }
    m_suggestion_cancels.clear();
}

// Every chosen engine is asked at once, and the box shows what each says as it comes.
void CommandBar::fetch_suggestions()
{
    cancel_suggestion_fetches();
    auto text = input_text().simplified();
    if (text == m_suggestions_query && !m_suggestions.is_empty())
        return;
    m_suggestions.clear();
    m_suggestions_query = text;
    if (text.isEmpty() || !fetches_suggestions() || WebView::location_looks_like_url(ak_string_from_qstring(text))) {
        update_rows();
        return;
    }
    QPointer<CommandBar> self = this;
    for (auto const& engine : selected_engines()) {
        if (!engine.suggestions_url.has_value())
            continue;
        auto cancel = Application::the().fetch_remote_suggestions(engine, ak_string_from_qstring(text), m_window.is_private(),
            [self, engine, text](WebView::AutocompleteHost::RemoteResponse response) {
                if (!self || self->m_suggestions_query != text || response.had_network_error)
                    return;
                if (response.response_code.has_value() && *response.response_code != 200)
                    return;
                auto content_type = response.content_type.has_value() ? Optional<ByteString const&> { *response.content_type } : Optional<ByteString const&> {};
                auto result = WebView::Autocomplete::received_autocomplete_response(content_type, StringView { response.body.bytes() });
                if (result.is_error())
                    return;
                for (auto const& suggestion : result.value()) {
                    auto text = qstring_from_ak_string(suggestion).simplified();
                    if (text.isEmpty())
                        continue;
                    auto existing = self->m_suggestions.find_if([&](auto const& entry) { return entry.first.compare(text, Qt::CaseInsensitive) == 0; });
                    if (existing != self->m_suggestions.end()) {
                        if (!has_engine(existing->second, engine.name))
                            existing->second.append(engine);
                    } else {
                        self->m_suggestions.append({ text, { engine } });
                    }
                }
                self->update_rows();
            });
        m_suggestion_cancels.append(AK::move(cancel));
    }
}

}
