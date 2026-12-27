// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QListWidget>
#include <QThreadPool>

#include "ModInfo.h"

/// The mods of one instance, with their icons loaded in the background.
class ModList : public QListWidget {
    Q_OBJECT
   public:
    enum IconSize { NoIcons, SmallIcons, LargeIcons };

    explicit ModList(QWidget* parent);
    ~ModList() override;

    /// Lists a mods folder. Listing the same folder again keeps the scroll position.
    void showFolder(const QString& path);
    void setFilter(const QString& text);
    IconSize iconMode() const { return m_iconSize; }
    void setIconMode(IconSize size);

   private:
    void apply(const QString& path, const ModInfo& info);
    void applyFilter();

    QThreadPool m_pool;
    QString m_folder;
    QString m_filter;
    IconSize m_iconSize;
    int m_generation = 0;
    bool m_sortPending = false;
};
