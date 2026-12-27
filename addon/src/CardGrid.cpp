// SPDX-License-Identifier: GPL-3.0-only
#include "CardGrid.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QFile>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <map>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QScrollBar>
#include <QTimer>
#include <QUrl>

namespace {
constexpr int kMargin = 24;
constexpr int kGap = 16;
constexpr int kHeaderHeight = 34;
constexpr int kCardWidth = 176;
constexpr int kRowHeight = 88;
constexpr int kRowWidth = 300;

QColor mutedText(const QPalette& palette)
{
    const QColor text = palette.color(QPalette::Text), base = palette.color(QPalette::Base);
    auto mix = [](int a, int b) { return (a * 65 + b * 35) / 100; };
    return QColor(mix(text.red(), base.red()), mix(text.green(), base.green()), mix(text.blue(), base.blue()));
}
}  // namespace

PackInfo readPackInfo(const QString& instanceRoot)
{
    PackInfo info;
    QFile file(instanceRoot + QStringLiteral("/mmc-pack.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        return info;
    }
    static const QHash<QString, QString> loaders{ { "net.neoforged", "NeoForge" },
                                                  { "net.minecraftforge", "Forge" },
                                                  { "net.fabricmc.fabric-loader", "Fabric" },
                                                  { "org.quiltmc.quilt-loader", "Quilt" },
                                                  { "com.mumfrey.liteloader", "LiteLoader" } };
    const auto components = QJsonDocument::fromJson(file.readAll()).object()["components"].toArray();
    for (const auto& value : components) {
        const auto component = value.toObject();
        const auto uid = component["uid"].toString();
        if (uid == QLatin1String("net.minecraft")) {
            info.minecraft = component["version"].toString();
        } else if (loaders.contains(uid)) {
            info.loader = loaders.value(uid);
        }
    }
    return info;
}

QPixmap packArt(const QIcon& icon, int size, qreal dpr)
{
    const QString key = QStringLiteral("blackforge-%1-%2-%3").arg(icon.cacheKey()).arg(size).arg(dpr);
    QPixmap result;
    if (QPixmapCache::find(key, &result)) {
        return result;
    }
    const int side = qRound(size * dpr);
    QImage canvas(side, side, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);
    QImage source = icon.pixmap(QSize(side, side), 1.0).toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (!source.isNull()) {
        source.setDevicePixelRatio(1);
        const int right = source.width() - 1, bottom = source.height() - 1;
        // icons with transparent corners get a margin, square artwork fills the card
        const bool cutout = qAlpha(source.pixel(0, 0)) < 128 || qAlpha(source.pixel(right, 0)) < 128 ||
                            qAlpha(source.pixel(0, bottom)) < 128 || qAlpha(source.pixel(right, bottom)) < 128;
        const int target = cutout ? side * 7 / 10 : side;
        source = source.scaled(target, target, cutout ? Qt::KeepAspectRatio : Qt::KeepAspectRatioByExpanding,
                               source.width() <= 32 ? Qt::FastTransformation : Qt::SmoothTransformation);
        QPainter painter(&canvas);
        painter.drawImage((side - source.width()) / 2, (side - source.height()) / 2, source);
    }
    result = QPixmap::fromImage(canvas);
    result.setDevicePixelRatio(dpr);
    QPixmapCache::insert(key, result);
    return result;
}

CardGrid::CardGrid(QAbstractItemView* source, LayoutKind kind, QWidget* parent)
    : QAbstractScrollArea(parent), m_source(source), m_kind(kind)
{
    setObjectName(QStringLiteral("bfGrid"));
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    viewport()->setMouseTracking(true);
    setAcceptDrops(true);
    viewport()->setAcceptDrops(true);

    auto* model = source->model();
    for (auto signal : { SIGNAL(modelReset()), SIGNAL(layoutChanged()), SIGNAL(dataChanged(QModelIndex, QModelIndex)),
                         SIGNAL(rowsInserted(QModelIndex, int, int)), SIGNAL(rowsRemoved(QModelIndex, int, int)),
                         SIGNAL(rowsMoved(QModelIndex, int, int, QModelIndex, int)) }) {
        // queued, so that the launcher's own view has finished updating
        connect(model, signal, this, SLOT(rebuild()), Qt::QueuedConnection);
    }
    connect(source->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& current) {
        for (const auto& card : m_cards) {
            if (card.index == current) {
                ensureVisible(card.rect);
            }
        }
        viewport()->update();
    });
    connect(verticalScrollBar(), &QScrollBar::valueChanged, viewport(), [this] { viewport()->update(); });
    rebuild();
}

void CardGrid::setFilter(const QString& text)
{
    m_filter = text.trimmed();
    rebuild();
}

void CardGrid::select(const QModelIndex& index)
{
    if (m_source) {
        m_source->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
    }
}

bool CardGrid::isRunning(const QModelIndex& index) const
{
    return m_running.contains(static_cast<QObject*>(index.data(PointerRole).value<void*>()));
}

void CardGrid::onRunningChanged(bool running)
{
    if (running) {
        m_running.insert(sender());
    } else {
        m_running.remove(sender());
    }
    viewport()->update();
    emit runningChanged();
}

void CardGrid::rebuild()
{
    if (!m_source || !m_source->model()) {
        return;
    }
    m_info.clear();
    auto* model = m_source->model();
    for (int row = 0; row < model->rowCount(); ++row) {
        const auto index = model->index(row, 0);
        // The model hands out instances as void*. An instance is a QObject first, so this is its QObject.
        auto* instance = static_cast<QObject*>(index.data(PointerRole).value<void*>());
        if (instance && !m_watched.contains(instance)) {
            m_watched.insert(instance);
            connect(instance, SIGNAL(runningStatusChanged(bool)), this, SLOT(onRunningChanged(bool)));
            connect(instance, &QObject::destroyed, this, [this](QObject* gone) {
                m_watched.remove(gone);
                m_running.remove(gone);
            });
        }
        const auto group = index.data(GroupRole).toString();
        if (!m_collapsed.contains(group)) {
            m_collapsed.insert(group, m_source->visualRect(index).isEmpty());
        }
    }
    layoutCards();
}

void CardGrid::layoutCards()
{
    m_cards.clear();
    m_headers.clear();
    if (!m_source || !m_source->model()) {
        return;
    }
    auto* model = m_source->model();
    auto lessThan = [](const QString& a, const QString& b) { return QString::localeAwareCompare(a, b) < 0; };
    std::map<QString, QList<QModelIndex>, decltype(lessThan)> groups(lessThan);
    for (int row = 0; row < model->rowCount(); ++row) {
        const auto index = model->index(row, 0);
        if (m_filter.isEmpty() || index.data().toString().contains(m_filter, Qt::CaseInsensitive)) {
            groups[index.data(GroupRole).toString()].append(index);
        }
    }

    const int width = viewport()->width() - 2 * kMargin;
    const bool cards = m_kind == LayoutKind::Cards;
    const int minimum = cards ? kCardWidth : kRowWidth;
    m_columns = qMax(1, (width + kGap) / (minimum + kGap));
    const int itemWidth = cards ? minimum : (width - (m_columns - 1) * kGap) / m_columns;
    const int itemHeight = cards ? itemWidth + 68 : kRowHeight;
    // a single unnamed group needs no heading
    const bool showHeaders = groups.size() > 1 || (groups.size() == 1 && !groups.begin()->first.isEmpty());

    int y = 8;
    for (const auto& [group, items] : groups) {
        if (showHeaders) {
            m_headers.append({ group, QRect(kMargin, y, width, kHeaderHeight) });
            y += kHeaderHeight + 4;
            if (m_collapsed.value(group) && m_filter.isEmpty()) {
                continue;
            }
        }
        for (int i = 0; i < items.size(); ++i) {
            const auto root = items[i].data(Qt::ToolTipRole).toString();
            if (!m_info.contains(root)) {
                m_info.insert(root, readPackInfo(root));
            }
            const QRect rect(kMargin + (i % m_columns) * (itemWidth + kGap), y + (i / m_columns) * (itemHeight + kGap), itemWidth, itemHeight);
            m_cards.append({ items[i], rect, m_info.value(root) });
        }
        y += int((items.size() + m_columns - 1) / m_columns) * (itemHeight + kGap) + 8;
    }

    verticalScrollBar()->setSingleStep(48);
    verticalScrollBar()->setPageStep(viewport()->height());
    verticalScrollBar()->setRange(0, qMax(0, y - viewport()->height()));
    viewport()->update();
}

void CardGrid::ensureVisible(const QRect& rect)
{
    auto* bar = verticalScrollBar();
    if (rect.top() < bar->value()) {
        bar->setValue(rect.top() - 8);
    } else if (rect.bottom() > bar->value() + viewport()->height()) {
        bar->setValue(rect.bottom() + 8 - viewport()->height());
    }
}

int CardGrid::cardAt(const QPoint& pos) const
{
    const QPoint point = pos + QPoint(0, verticalScrollBar()->value());
    for (int i = 0; i < m_cards.size(); ++i) {
        if (m_cards[i].rect.contains(point)) {
            return i;
        }
    }
    return -1;
}

int CardGrid::headerAt(const QPoint& pos) const
{
    const QPoint point = pos + QPoint(0, verticalScrollBar()->value());
    for (int i = 0; i < m_headers.size(); ++i) {
        if (m_headers[i].rect.contains(point)) {
            return i;
        }
    }
    return -1;
}

QRect CardGrid::playRect(const Card& card) const
{
    if (m_kind == LayoutKind::Cards) {
        return QRect(card.rect.left() + 12, card.rect.top() + card.rect.width() - 46, card.rect.width() - 24, 34);
    }
    return QRect(card.rect.left() + 12 + 32 - 20, card.rect.top() + 12 + 32 - 20, 40, 40);
}

QRect CardGrid::menuRect(const Card& card) const
{
    if (m_kind == LayoutKind::Cards) {
        return QRect(card.rect.right() - 38, card.rect.top() + 8, 30, 30);
    }
    return QRect(card.rect.right() - 38, card.rect.center().y() - 15, 30, 30);
}

static void paintTriangle(QPainter& painter, const QPointF& center, qreal size)
{
    painter.drawPolygon(QPolygonF{ center + QPointF(-size * 0.4, -size * 0.55), center + QPointF(size * 0.6, 0), center + QPointF(-size * 0.4, size * 0.55) });
}

void CardGrid::paintCard(QPainter& painter, const Card& card, bool hovered)
{
    // the stylesheet changes this widget's own palette, so read the theme's
    const auto pal = QApplication::palette();
    const QColor accent = pal.color(QPalette::Highlight);
    const QColor onAccent = pal.color(QPalette::HighlightedText);
    const bool cards = m_kind == LayoutKind::Cards;
    const bool selected = m_source && m_source->currentIndex() == card.index;
    const bool running = isRunning(card.index);
    const QRectF rect(card.rect);
    const qreal radius = cards ? 6 : 14;
    const auto icon = qvariant_cast<QIcon>(card.index.data(Qt::DecorationRole));
    const qreal dpr = devicePixelRatioF();

    QPainterPath outline;
    outline.addRoundedRect(rect, radius, radius);
    painter.fillPath(outline, pal.color(hovered ? QPalette::Button : QPalette::Window));

    QRect art, text;
    if (cards) {
        art = QRect(card.rect.topLeft(), QSize(card.rect.width(), card.rect.width()));
        text = QRect(card.rect.left() + 12, art.bottom() + 10, card.rect.width() - 24, 50);
        painter.save();
        painter.setClipPath(outline, Qt::IntersectClip);
        painter.fillRect(art, pal.color(QPalette::Button).lighter(115));
        painter.drawPixmap(art.topLeft(), packArt(icon, art.width(), dpr));
        if (hovered) {
            painter.fillRect(art, QColor(0, 0, 0, 110));
        }
        painter.restore();
    } else {
        art = QRect(card.rect.left() + 12, card.rect.top() + 12, 64, 64);
        text = QRect(art.right() + 14, card.rect.top() + 21, card.rect.right() - art.right() - 58, 50);
        painter.save();
        QPainterPath artPath;
        artPath.addRoundedRect(art, 12, 12);
        painter.setClipPath(artPath, Qt::IntersectClip);
        painter.fillRect(art, pal.color(QPalette::Button).lighter(115));
        painter.drawPixmap(art.topLeft(), packArt(icon, art.width(), dpr));
        if (hovered) {
            painter.fillRect(art, QColor(0, 0, 0, 120));
        }
        painter.restore();
    }

    QFont bold = font();
    bold.setBold(true);
    painter.setFont(bold);
    painter.setPen(pal.color(QPalette::Text));
    const QFontMetrics boldMetrics(bold);
    painter.drawText(QRect(text.left(), text.top(), text.width(), boldMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
                     boldMetrics.elidedText(card.index.data().toString(), Qt::ElideRight, text.width()));
    painter.setFont(font());
    const QString second = running ? tr("Running") : card.info.summary();
    painter.setPen(running ? accent : mutedText(pal));
    painter.drawText(QRect(text.left(), text.top() + boldMetrics.height() + 4, text.width(), fontMetrics().height()),
                     Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(second, Qt::ElideRight, text.width()));

    painter.setPen(Qt::NoPen);
    if (hovered) {
        const QRect play = playRect(card);
        const QPoint mouse = m_mouse + QPoint(0, verticalScrollBar()->value());
        painter.setBrush(play.contains(mouse) ? accent.lighter(112) : accent);
        if (cards) {
            painter.drawRoundedRect(play, 4, 4);
            painter.setPen(onAccent);
            painter.setFont(bold);
            painter.drawText(play, Qt::AlignCenter, running ? tr("Stop") : tr("Play"));
        } else {
            painter.drawEllipse(play);
            painter.setBrush(onAccent);
            if (running) {
                painter.drawRect(QRectF(play.center().x() - 5, play.center().y() - 5, 12, 12));
            } else {
                paintTriangle(painter, QRectF(play).center(), 14);
            }
        }

        const QRect menu = menuRect(card);
        painter.setPen(Qt::NoPen);
        if (cards || menu.contains(mouse)) {
            painter.setBrush(menu.contains(mouse) ? pal.color(QPalette::Button).lighter(140) : QColor(0, 0, 0, 170));
            painter.drawRoundedRect(menu, 4, 4);
        }
        painter.setBrush(cards ? QColor(Qt::white) : pal.color(QPalette::Text));
        for (int i = -1; i <= 1; ++i) {
            painter.drawEllipse(QRectF(menu).center() + QPointF(0, i * 6), 1.8, 1.8);
        }
    }

    if (selected && (hasFocus() || !cards)) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(accent, 2));
        painter.drawRoundedRect(rect.adjusted(1, 1, -1, -1), radius, radius);
    }
}

void CardGrid::paintEvent(QPaintEvent*)
{
    QPainter painter(viewport());
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);

    if (m_cards.isEmpty() && m_headers.isEmpty()) {
        painter.setPen(mutedText(QApplication::palette()));
        painter.drawText(viewport()->rect(), Qt::AlignCenter,
                         m_filter.isEmpty() ? tr("No modpacks yet. Use Create or Browse to add one.") : tr("Nothing matches your search."));
        return;
    }

    const int offset = verticalScrollBar()->value();
    painter.translate(0, -offset);
    const QRect visible(0, offset, viewport()->width(), viewport()->height());

    for (const auto& header : m_headers) {
        if (!header.rect.intersects(visible)) {
            continue;
        }
        QFont bold = font();
        bold.setBold(true);
        painter.setFont(bold);
        painter.setPen(mutedText(QApplication::palette()));
        const QString name = header.group.isEmpty() ? tr("Ungrouped") : header.group;
        painter.drawText(header.rect.adjusted(20, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, name);
        painter.setPen(Qt::NoPen);
        painter.setBrush(mutedText(QApplication::palette()));
        painter.save();
        painter.translate(header.rect.left() + 6, header.rect.center().y() + 1);
        painter.rotate(m_collapsed.value(header.group) && m_filter.isEmpty() ? 0 : 90);
        paintTriangle(painter, QPointF(0, 0), 8);
        painter.restore();
    }
    const int hovered = m_mouse.x() >= 0 ? cardAt(m_mouse) : -1;
    for (int i = 0; i < m_cards.size(); ++i) {
        if (m_cards[i].rect.intersects(visible) && m_cards[i].index.isValid()) {
            paintCard(painter, m_cards[i], i == hovered);
        }
    }
}

void CardGrid::resizeEvent(QResizeEvent*)
{
    layoutCards();
}

void CardGrid::mouseMoveEvent(QMouseEvent* event)
{
    m_mouse = event->pos();
    setCursor(cardAt(m_mouse) >= 0 || headerAt(m_mouse) >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    viewport()->update();
}

bool CardGrid::viewportEvent(QEvent* event)
{
    if (event->type() == QEvent::Leave) {
        m_mouse = { -1, -1 };
        viewport()->update();
    }
    return QAbstractScrollArea::viewportEvent(event);
}

void CardGrid::mousePressEvent(QMouseEvent* event)
{
    m_pressed = cardAt(event->pos());
    if (m_pressed >= 0) {
        select(m_cards[m_pressed].index);
    }
}

void CardGrid::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const int header = headerAt(event->pos());
    if (header >= 0) {
        const auto group = m_headers[header].group;
        const bool collapsed = !m_collapsed.value(group);
        m_collapsed[group] = collapsed;
        // lets the launcher remember it
        QMetaObject::invokeMethod(m_source, "groupStateChanged", Q_ARG(QString, group), Q_ARG(bool, collapsed));
        layoutCards();
        return;
    }
    const int index = cardAt(event->pos());
    if (index < 0 || index != m_pressed) {
        return;
    }
    m_pressed = -1;
    const Card card = m_cards[index];
    const QPoint point = event->pos() + QPoint(0, verticalScrollBar()->value());
    if (playRect(card).contains(point)) {
        emit playClicked(card.index);
    } else if (menuRect(card).contains(point)) {
        emit menuRequested(card.index, event->globalPosition().toPoint());
    } else {
        emit opened(card.index);
    }
}

void CardGrid::mouseDoubleClickEvent(QMouseEvent* event)
{
    // a single click already opens the pack
    mousePressEvent(event);
}

void CardGrid::contextMenuEvent(QContextMenuEvent* event)
{
    const int index = cardAt(event->pos());
    if (index >= 0) {
        select(m_cards[index].index);
        emit menuRequested(m_cards[index].index, event->globalPos());
    }
}

void CardGrid::keyPressEvent(QKeyEvent* event)
{
    int current = -1;
    for (int i = 0; i < m_cards.size(); ++i) {
        if (m_source && m_cards[i].index == m_source->currentIndex()) {
            current = i;
        }
    }
    int next = current;
    switch (event->key()) {
        case Qt::Key_Left:
            next = current - 1;
            break;
        case Qt::Key_Right:
            next = current + 1;
            break;
        case Qt::Key_Up:
            next = current - m_columns;
            break;
        case Qt::Key_Down:
            next = current + m_columns;
            break;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (current >= 0) {
                emit opened(m_cards[current].index);
            }
            return;
        default:
            QAbstractScrollArea::keyPressEvent(event);
            return;
    }
    if (!m_cards.isEmpty()) {
        select(m_cards[qBound(0, next, int(m_cards.size()) - 1)].index);
    }
}

void CardGrid::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void CardGrid::dragMoveEvent(QDragMoveEvent* event)
{
    event->acceptProposedAction();
}

void CardGrid::dropEvent(QDropEvent* event)
{
    // modpack files dropped here import the same way as in the standard view
    QMetaObject::invokeMethod(m_source, "droppedURLs", Q_ARG(QList<QUrl>, event->mimeData()->urls()));
    event->acceptProposedAction();
}
