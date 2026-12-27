// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QMainWindow>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QWidget>

#include "CardGrid.h"
#include "ModList.h"

class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QToolBar;

/// Replaces the launcher's main page while the add-on is active and puts everything back in detach().
class Library : public QWidget {
    Q_OBJECT
   public:
    static Library* attach(QMainWindow* window, LayoutKind kind);
    void detach();

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    Library(QMainWindow* window, QAbstractItemView* view, LayoutKind kind);

    QWidget* buildHeader();
    QWidget* buildDetails();
    void showFilterMenu();
    void updateModsTitle();
    void openPack(const QModelIndex& index);
    void showLibrary();
    void refreshDetails();
    void refreshMods();
    void playOrStop(const QModelIndex& index);
    void showMenu(const QModelIndex& index, const QPoint& globalPos);
    void rename(const QModelIndex& index);
    void addInstance(const QStringList& pages);
    void trigger(const char* action);
    QAction* action(const char* name) const;
    void arrangeToolbars();

    QMainWindow* m_window;
    QPointer<QAbstractItemView> m_view;
    LayoutKind m_kind;
    CardGrid* m_grid = nullptr;
    QStackedWidget* m_stack = nullptr;
    QPersistentModelIndex m_open;
    QLabel* m_art = nullptr;
    QLabel* m_name = nullptr;
    QLabel* m_info = nullptr;
    QLabel* m_modsTitle = nullptr;
    QPushButton* m_play = nullptr;
    ModList* m_mods = nullptr;
    QLineEdit* m_modSearch = nullptr;
    QPushButton* m_filter = nullptr;

    // what to put back
    Qt::ToolBarArea m_oldArea = Qt::TopToolBarArea;
    bool m_movedToolbar = false;
    bool m_hidInstanceBar = false;
    bool m_removedAdd = false;
    QPointer<QToolBar> m_mainBar;
    QPointer<QToolBar> m_instanceBar;
};
