// SPDX-License-Identifier: GPL-3.0-only
#include "ModList.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSettings>
#include <QStyledItemDelegate>
#include <QTimer>

namespace {

enum Role { PathRole = Qt::UserRole + 1, VersionRole, FileRole, DisabledRole, IconRole, SourceRole, TimeRole, SizeRole };

QSettings settings()
{
    return QSettings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("BlackForge"), QStringLiteral("PrismAddon"));
}

QHash<QString, ModInfo>& cache()
{
    static QHash<QString, ModInfo> entries;  // main thread only
    return entries;
}

class ModItem : public QListWidgetItem {
   public:
    using QListWidgetItem::QListWidgetItem;
    bool operator<(const QListWidgetItem& other) const override
    {
        const auto& view = static_cast<const ModList*>(listWidget())->view();
        const bool disabled = data(DisabledRole).toBool();
        if (view.disabledLast && disabled != other.data(DisabledRole).toBool()) {
            return !disabled;
        }
        // newest and largest first
        const int role = view.sort == ModList::ByNewest ? TimeRole : SizeRole;
        if (view.sort != ModList::ByName && data(role).toLongLong() != other.data(role).toLongLong()) {
            return data(role).toLongLong() > other.data(role).toLongLong();
        }
        return QString::localeAwareCompare(text().toLower(), other.text().toLower()) < 0;
    }
};

class ModDelegate : public QStyledItemDelegate {
   public:
    explicit ModDelegate(ModList* list) : QStyledItemDelegate(list), m_list(list) {}

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override
    {
        const int line = option.fontMetrics.height();
        switch (m_list->iconMode()) {
            case ModList::LargeIcons:
                return { 100, qMax(64, 2 * line + 20) };
            case ModList::SmallIcons:
                return { 100, qMax(34, line + 14) };
            default:
                return { 100, line + 14 };
        }
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const auto palette = QApplication::palette();
        const bool large = m_list->iconMode() == ModList::LargeIcons;
        const bool disabled = index.data(DisabledRole).toBool();
        QColor text = palette.color(QPalette::Text);
        QColor muted = text;
        muted.setAlphaF(0.65f);
        if (disabled) {
            text = muted;
        }

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setRenderHint(QPainter::SmoothPixmapTransform);
        if (option.features & QStyleOptionViewItem::Alternate) {
            painter->fillRect(option.rect, palette.color(QPalette::AlternateBase));
        }
        if (option.state & QStyle::State_MouseOver) {
            painter->fillRect(option.rect, palette.color(QPalette::Window));
        }

        QRect rect = option.rect.adjusted(12, 0, -12, 0);
        if (m_list->iconMode() != ModList::NoIcons) {
            const int side = large ? 48 : 22;
            const QRect box(rect.left(), rect.center().y() - side / 2 + 1, side, side);
            paintIcon(painter, box, index, disabled);
            rect.setLeft(box.right() + (large ? 14 : 10));
        }

        const QString name = index.data().toString();
        const QString version = index.data(VersionRole).toString();
        QFont font = option.font;
        if (large) {
            font.setBold(true);
        }
        const QFontMetrics metrics(font);
        const QString suffix = disabled ? ModList::tr("Disabled") : QString();
        const int suffixWidth = suffix.isEmpty() ? 0 : option.fontMetrics.horizontalAdvance(suffix) + 16;
        painter->setPen(muted);
        painter->setFont(option.font);
        painter->drawText(rect, Qt::AlignRight | Qt::AlignVCenter, suffix);
        rect.setRight(rect.right() - suffixWidth);

        if (large) {
            const int total = metrics.height() + 3 + option.fontMetrics.height();
            const QRect top(rect.left(), rect.center().y() - total / 2, rect.width(), metrics.height());
            const QRect bottom(rect.left(), top.bottom() + 4, rect.width(), option.fontMetrics.height());
            QString second = index.data(FileRole).toString();
            if (!version.isEmpty()) {
                second = version + QStringLiteral("  ·  ") + second;
            }
            painter->drawText(bottom, Qt::AlignLeft | Qt::AlignVCenter, option.fontMetrics.elidedText(second, Qt::ElideRight, bottom.width()));
            painter->setPen(text);
            painter->setFont(font);
            painter->drawText(top, Qt::AlignLeft | Qt::AlignVCenter, metrics.elidedText(name, Qt::ElideRight, top.width()));
        } else {
            const QString shown = option.fontMetrics.elidedText(name, Qt::ElideRight, rect.width() * 2 / 3);
            painter->drawText(rect, Qt::AlignRight | Qt::AlignVCenter,
                              option.fontMetrics.elidedText(version, Qt::ElideRight, rect.width() - option.fontMetrics.horizontalAdvance(shown) - 16));
            painter->setPen(text);
            painter->drawText(rect, Qt::AlignLeft | Qt::AlignVCenter, shown);
        }
        painter->restore();
    }

   private:
    static void paintIcon(QPainter* painter, const QRect& box, const QModelIndex& index, bool disabled)
    {
        const auto palette = QApplication::palette();
        painter->save();
        painter->setOpacity(disabled ? 0.45 : 1.0);
        QPainterPath shape;
        const qreal radius = box.width() / 7.0;
        shape.addRoundedRect(box, radius, radius);
        painter->fillPath(shape, palette.color(QPalette::Button));
        const auto image = index.data(IconRole).value<QImage>();
        if (!image.isNull()) {
            painter->setClipPath(shape);
            const QSize size = image.size().scaled(box.size(), Qt::KeepAspectRatio);
            const QRect target(QPoint(box.center().x() - size.width() / 2 + 1, box.center().y() - size.height() / 2 + 1), size);
            painter->setRenderHint(QPainter::SmoothPixmapTransform, image.width() > 32);
            const qreal dpr = painter->device()->devicePixelRatioF();
            if (image.width() > target.width() * dpr) {
                // scaling down in one good step looks much better than the painter's own
                painter->drawImage(target, image.scaled(size * dpr, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
            } else {
                painter->drawImage(target, image);
            }
        } else {
            // no icon in the jar: show the first letter
            QFont font = painter->font();
            font.setBold(true);
            font.setPixelSize(box.height() / 2);
            painter->setFont(font);
            painter->setPen(palette.color(QPalette::Highlight));
            painter->drawText(box, Qt::AlignCenter, index.data().toString().left(1).toUpper());
        }
        painter->restore();
    }

    ModList* m_list;
};

}  // namespace

ModList::ModList(QWidget* parent) : QListWidget(parent)
{
    m_iconSize = IconSize(qBound(0, settings().value(QStringLiteral("modIcons"), int(LargeIcons)).toInt(), int(LargeIcons)));
    m_view.sort = SortBy(qBound(0, settings().value(QStringLiteral("modSort"), int(ByName)).toInt(), int(BySize)));
    m_view.disabledLast = settings().value(QStringLiteral("disabledLast"), false).toBool();
    m_pool.setMaxThreadCount(4);
    setItemDelegate(new ModDelegate(this));
    setAlternatingRowColors(true);
    setSelectionMode(QAbstractItemView::NoSelection);
    setFocusPolicy(Qt::NoFocus);
    setMouseTracking(true);
    setUniformItemSizes(true);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
}

ModList::~ModList()
{
    m_pool.clear();
    m_pool.waitForDone();
}

void ModList::setIconMode(IconSize size)
{
    m_iconSize = size;
    settings().setValue(QStringLiteral("modIcons"), int(size));
    scheduleDelayedItemsLayout();
    viewport()->update();
}

void ModList::setView(const View& view)
{
    m_view = view;
    // Sorting is a preference and is remembered. Filters aren't, so no mod stays hidden by surprise.
    settings().setValue(QStringLiteral("modSort"), int(view.sort));
    settings().setValue(QStringLiteral("disabledLast"), view.disabledLast);
    sortItems();
    applyFilter();
}

int ModList::visibleCount() const
{
    int visible = 0;
    for (int i = 0; i < count(); ++i) {
        visible += item(i)->isHidden() ? 0 : 1;
    }
    return visible;
}

void ModList::setFilter(const QString& text)
{
    m_filter = text.trimmed();
    applyFilter();
}

void ModList::applyFilter()
{
    for (int i = 0; i < count(); ++i) {
        auto* row = item(i);
        const bool disabled = row->data(DisabledRole).toBool();
        const bool matches = row->text().contains(m_filter, Qt::CaseInsensitive) ||
                             row->data(FileRole).toString().contains(m_filter, Qt::CaseInsensitive);
        const bool shown = m_view.show == ShowAll || (m_view.show == ShowDisabled) == disabled;
        row->setHidden(!matches || !shown || !(m_view.sources & row->data(SourceRole).toInt()));
    }
    emit listChanged();
}

void ModList::showFolder(const QString& path)
{
    const int scroll = path == m_folder ? verticalScrollBar()->value() : 0;
    m_folder = path;
    m_pool.clear();
    const int generation = ++m_generation;
    clear();

    // the launcher keeps readable names of downloaded mods in .index
    const QDir mods(path);
    QHash<QString, QString> names;
    QHash<QString, int> sources;
    static const QRegularExpression nameLine(QStringLiteral(R"(^name\s*=\s*['"](.*)['"]\s*$)"), QRegularExpression::MultilineOption);
    static const QRegularExpression fileLine(QStringLiteral(R"(^filename\s*=\s*['"](.*)['"]\s*$)"), QRegularExpression::MultilineOption);
    const QDir index(mods.filePath(QStringLiteral(".index")));
    for (const auto& entry : index.entryInfoList({ QStringLiteral("*.pw.toml") }, QDir::Files)) {
        QFile metadata(entry.filePath());
        if (metadata.open(QIODevice::ReadOnly)) {
            const QString content = QString::fromUtf8(metadata.readAll());
            const QString file = fileLine.match(content).captured(1);
            names.insert(file, nameLine.match(content).captured(1));
            sources.insert(file, content.contains(QLatin1String("[update.curseforge]")) ? CurseForge
                                 : content.contains(QLatin1String("[update.modrinth]")) ? Modrinth
                                                                                        : OtherSource);
        }
    }

    for (const auto& entry : mods.entryInfoList({ QStringLiteral("*.jar"), QStringLiteral("*.jar.disabled") }, QDir::Files)) {
        QString file = entry.fileName();
        const bool disabled = file.endsWith(QLatin1String(".disabled"));
        if (disabled) {
            file.chop(9);
        }
        const QString key = entry.filePath() + QLatin1Char('|') + QString::number(entry.size()) + QLatin1Char('|') +
                            QString::number(entry.lastModified().toMSecsSinceEpoch());
        auto* row = new ModItem(names.value(file).isEmpty() ? file.chopped(4) : names.value(file));
        row->setData(PathRole, key);
        row->setData(FileRole, file);
        row->setData(DisabledRole, disabled);
        row->setData(SourceRole, sources.value(file, OtherSource));
        // when it arrived in this folder; the modified date can be the download's own
        const auto added = entry.birthTime().isValid() ? entry.birthTime() : entry.lastModified();
        row->setData(TimeRole, added.toMSecsSinceEpoch());
        row->setData(SizeRole, entry.size());
        // names from the launcher are better than the ones in the jar
        row->setData(Qt::UserRole, !names.value(file).isEmpty());
        addItem(row);
        if (cache().contains(key)) {
            apply(key, cache().value(key));
            continue;
        }
        m_pool.start([self = QPointer<ModList>(this), key, jar = entry.filePath(), generation] {
            const ModInfo info = readModInfo(jar);
            QMetaObject::invokeMethod(
                qApp,
                [self, key, info, generation] {
                    cache().insert(key, info);
                    if (self && self->m_generation == generation) {
                        self->apply(key, info);
                    }
                },
                Qt::QueuedConnection);
        });
    }
    sortItems();
    applyFilter();
    doItemsLayout();
    verticalScrollBar()->setValue(scroll);
}

void ModList::apply(const QString& key, const ModInfo& info)
{
    for (int i = 0; i < count(); ++i) {
        auto* row = item(i);
        if (row->data(PathRole).toString() != key) {
            continue;
        }
        row->setData(VersionRole, info.version);
        row->setData(IconRole, info.icon);
        if (!row->data(Qt::UserRole).toBool() && !info.name.isEmpty()) {
            row->setText(info.name);
            if (!m_sortPending) {
                m_sortPending = true;
                QTimer::singleShot(150, this, [this] {
                    m_sortPending = false;
                    sortItems();
                    applyFilter();
                });
            }
        }
        row->setToolTip(row->data(FileRole).toString());
        break;
    }
}
