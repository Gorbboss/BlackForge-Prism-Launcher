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

    enum Show { ShowAll, ShowEnabled, ShowDisabled };
    enum Source { CurseForge = 1, Modrinth = 2, OtherSource = 4, AllSources = 7 };
    enum SortBy { ByName, ByNewest, BySize };

    /// What the filter menu controls.
    struct View {
        Show show = ShowAll;
        int sources = AllSources;
        SortBy sort = ByName;
        bool disabledLast = false;
        /// true if mods may be hidden
        bool filters() const { return show != ShowAll || sources != AllSources; }
    };
    const View& view() const { return m_view; }
    void setView(const View& view);
    int visibleCount() const;

    /// Lists a mods folder. Listing the same folder again keeps the scroll position.
    void showFolder(const QString& path);
    void setFilter(const QString& text);
    IconSize iconMode() const { return m_iconSize; }
    void setIconMode(IconSize size);

   signals:
    void listChanged();

   private:
    void apply(const QString& path, const ModInfo& info);
    void applyFilter();

    QThreadPool m_pool;
    QString m_folder;
    QString m_filter;
    IconSize m_iconSize;
    View m_view;
    int m_generation = 0;
    bool m_sortPending = false;
};
