// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QHash>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QSet>

enum class LayoutKind { Cards, Library };

/// Roles used by Prism Launcher's instance model.
enum InstanceRole { GroupRole = Qt::UserRole, PointerRole = 0x34B1CB48, IdRole = 0x34B1CB49 };

struct PackInfo {
    QString minecraft;
    QString loader;
    QString summary() const { return loader.isEmpty() ? minecraft : loader + QStringLiteral(" ") + minecraft; }
};

PackInfo readPackInfo(const QString& instanceRoot);
QPixmap packArt(const QIcon& icon, int size, qreal dpr);

/// Paints the launcher's instances as large cards. It has no data of its own: selection and
/// activation go through the launcher's instance view, so the launcher keeps doing the work.
class CardGrid : public QAbstractScrollArea {
    Q_OBJECT
   public:
    CardGrid(QAbstractItemView* source, LayoutKind kind, QWidget* parent);

    void setFilter(const QString& text);
    bool isRunning(const QModelIndex& index) const;
    void select(const QModelIndex& index);

   signals:
    void opened(const QModelIndex& index);
    void playClicked(const QModelIndex& index);
    void menuRequested(const QModelIndex& index, const QPoint& globalPos);
    void runningChanged();

   protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    bool viewportEvent(QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

   private slots:
    void rebuild();
    void onRunningChanged(bool running);

   private:
    struct Card {
        QPersistentModelIndex index;
        QRect rect;
        PackInfo info;
    };
    struct Header {
        QString group;
        QRect rect;
    };

    void layoutCards();
    int cardAt(const QPoint& pos) const;
    int headerAt(const QPoint& pos) const;
    QRect playRect(const Card& card) const;
    QRect menuRect(const Card& card) const;
    void paintCard(QPainter& painter, const Card& card, bool hovered);
    void ensureVisible(const QRect& rect);

    QPointer<QAbstractItemView> m_source;
    LayoutKind m_kind;
    QString m_filter;
    QList<Card> m_cards;
    QList<Header> m_headers;
    QHash<QString, bool> m_collapsed;
    QSet<QObject*> m_watched;
    QSet<QObject*> m_running;
    QHash<QString, PackInfo> m_info;
    QPoint m_mouse{ -1, -1 };
    int m_pressed = -1;
    int m_columns = 1;
};
