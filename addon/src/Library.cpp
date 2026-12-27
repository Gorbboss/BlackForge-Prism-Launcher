// SPDX-License-Identifier: GPL-3.0-only
#include "Library.h"

#include <QAction>
#include <QApplication>
#include <QBoxLayout>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QStackedWidget>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <memory>

Library* Library::attach(QMainWindow* window, LayoutKind kind)
{
    QAbstractItemView* view = nullptr;
    for (auto* candidate : window->findChildren<QAbstractItemView*>()) {
        if (candidate->inherits("InstanceView")) {
            view = candidate;
        }
    }
    // Anything unexpected means a launcher version this add-on doesn't know: leave the window alone.
    if (!view || !view->model() || !view->selectionModel() || !window->centralWidget() || !window->centralWidget()->layout()) {
        qWarning("BlackForge layout: this launcher version isn't supported, keeping the standard layout");
        return nullptr;
    }
    return new Library(window, view, kind);
}

Library::Library(QMainWindow* window, QAbstractItemView* view, LayoutKind kind)
    : QWidget(window->centralWidget()), m_window(window), m_view(view), m_kind(kind)
{
    setObjectName(QStringLiteral("bfLibrary"));
    setAttribute(Qt::WA_StyledBackground);

    m_grid = new CardGrid(view, kind, this);
    auto* library = new QWidget(this);
    auto* libraryLayout = new QVBoxLayout(library);
    libraryLayout->setContentsMargins(0, 0, 0, 0);
    libraryLayout->setSpacing(0);
    libraryLayout->addWidget(buildHeader());
    libraryLayout->addWidget(m_grid, 1);

    m_stack = new QStackedWidget(this);
    m_stack->addWidget(library);
    m_stack->addWidget(buildDetails());
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_stack);

    connect(m_grid, &CardGrid::opened, this, &Library::openPack);
    connect(m_grid, &CardGrid::playClicked, this, &Library::playOrStop);
    connect(m_grid, &CardGrid::menuRequested, this, &Library::showMenu);
    connect(m_grid, &CardGrid::runningChanged, this, &Library::refreshDetails);
    connect(view->model(), &QAbstractItemModel::dataChanged, this, &Library::refreshDetails, Qt::QueuedConnection);
    connect(view->model(), &QAbstractItemModel::rowsRemoved, this, &Library::refreshDetails, Qt::QueuedConnection);

    window->centralWidget()->layout()->addWidget(this);
    view->hide();
    arrangeToolbars();
    window->installEventFilter(this);
    m_grid->setFocus();
}

void Library::arrangeToolbars()
{
    m_mainBar = m_window->findChild<QToolBar*>(QStringLiteral("mainToolBar"));
    if (m_mainBar) {
        const auto area = m_window->toolBarArea(m_mainBar);
        if (area == Qt::TopToolBarArea || area == Qt::BottomToolBarArea) {
            m_oldArea = area;
            m_movedToolbar = true;
            m_mainBar->setAllowedAreas(Qt::AllToolBarAreas);
            m_window->addToolBar(Qt::LeftToolBarArea, m_mainBar);
        }
        // the page has its own create button
        if (auto* add = action("actionAddInstance"); add && m_mainBar->actions().value(0) == add) {
            m_mainBar->removeAction(add);
            m_removedAdd = true;
            if (auto* next = m_mainBar->actions().value(0); next && next->isSeparator()) {
                next->setVisible(false);
            }
        }
    }
    // Every action on this bar is on the pack page and in the pack menu instead.
    // It can be switched back on from the View menu.
    m_instanceBar = m_window->findChild<QToolBar*>(QStringLiteral("instanceToolBar"));
    if (m_instanceBar && !m_instanceBar->isHidden()) {
        m_hidInstanceBar = true;
        m_instanceBar->hide();
    }
}

void Library::detach()
{
    m_window->removeEventFilter(this);
    if (m_view) {
        m_view->show();
    }
    if (m_movedToolbar && m_mainBar && m_window->toolBarArea(m_mainBar) == Qt::LeftToolBarArea) {
        m_window->addToolBar(m_oldArea, m_mainBar);
    }
    if (m_removedAdd && m_mainBar) {
        auto* first = m_mainBar->actions().value(0);
        if (first && first->isSeparator()) {
            first->setVisible(true);
        }
        m_mainBar->insertAction(first, action("actionAddInstance"));
    }
    if (m_hidInstanceBar && m_instanceBar) {
        m_instanceBar->show();
    }
    hide();
    deleteLater();
}

bool Library::eventFilter(QObject* watched, QEvent* event)
{
    // The launcher saves its window state on close. Save the standard arrangement, so that
    // it looks normal if this add-on or the theme is removed before the next start.
    if (watched == m_window && event->type() == QEvent::Close) {
        const bool barHidden = m_hidInstanceBar && m_instanceBar && m_instanceBar->isHidden();
        const bool barMoved = m_movedToolbar && m_mainBar && m_window->toolBarArea(m_mainBar) == Qt::LeftToolBarArea;
        if (barHidden) {
            m_instanceBar->show();
        }
        if (barMoved) {
            m_window->addToolBar(m_oldArea, m_mainBar);
        }
        // put it back if the window stayed open after all
        QTimer::singleShot(0, this, [this, barHidden, barMoved] {
            if (!m_window->isVisible()) {
                return;
            }
            if (barHidden && m_instanceBar) {
                m_instanceBar->hide();
            }
            if (barMoved && m_mainBar) {
                m_window->addToolBar(Qt::LeftToolBarArea, m_mainBar);
            }
        });
    }
    // coming back from the instance window: mods may have been added or removed
    if (watched == m_window && event->type() == QEvent::WindowActivate && m_open.isValid()) {
        refreshMods();
    }
    return QWidget::eventFilter(watched, event);
}

QAction* Library::action(const char* name) const
{
    return m_window->findChild<QAction*>(QString::fromLatin1(name));
}

void Library::trigger(const char* name)
{
    if (auto* found = action(name)) {
        found->trigger();
    }
}

static QPushButton* button(const QString& text, const char* objectName, QWidget* parent)
{
    auto* result = new QPushButton(text, parent);
    result->setObjectName(QString::fromLatin1(objectName));
    result->setCursor(Qt::PointingHandCursor);
    result->setAutoDefault(false);
    return result;
}

QWidget* Library::buildHeader()
{
    auto* header = new QWidget(this);
    header->setObjectName(QStringLiteral("bfHeader"));
    auto* layout = new QVBoxLayout(header);
    layout->setContentsMargins(24, 16, 24, 14);
    layout->setSpacing(14);

    const bool cards = m_kind == LayoutKind::Cards;
    auto* search = new QLineEdit(header);
    search->setObjectName(QStringLiteral("bfSearch"));
    search->setPlaceholderText(cards ? tr("Search my modpacks") : tr("Search your library"));
    search->setClearButtonEnabled(true);
    connect(search, &QLineEdit::textChanged, m_grid, &CardGrid::setFilter);

    auto* create = button(cards ? tr("Create Custom Profile") : tr("Create new instance"), "bfPrimary", header);
    connect(create, &QPushButton::clicked, this, [this] { addInstance({}); });
    auto* import = button(tr("Import"), "bfSecondary", header);
    connect(import, &QPushButton::clicked, this, [this] { addInstance({ QStringLiteral("Import") }); });

    auto* top = new QHBoxLayout;
    top->setSpacing(4);
    if (cards) {
        // tabs first, then a row with search and the create buttons
        auto* mine = button(tr("My Modpacks"), "bfTab", header);
        mine->setCheckable(true);
        mine->setChecked(true);
        connect(mine, &QPushButton::clicked, mine, [mine] { mine->setChecked(true); });
        auto* browse = button(tr("Browse Modpacks"), "bfTab", header);
        connect(browse, &QPushButton::clicked, this, [this] { addInstance({ QStringLiteral("CurseForge"), QStringLiteral("Modrinth") }); });
        top->addWidget(mine);
        top->addWidget(browse);
        top->addStretch();
        layout->addLayout(top);

        auto* row = new QHBoxLayout;
        row->setSpacing(8);
        search->setMaximumWidth(340);
        row->addWidget(search, 1);
        row->addStretch();
        row->addWidget(import);
        row->addWidget(create);
        layout->addLayout(row);
    } else {
        auto* title = new QLabel(tr("Library"), header);
        title->setObjectName(QStringLiteral("bfTitle"));
        auto* browse = button(tr("Discover content"), "bfSecondary", header);
        connect(browse, &QPushButton::clicked, this, [this] { addInstance({ QStringLiteral("Modrinth"), QStringLiteral("CurseForge") }); });
        top->setSpacing(8);
        top->addWidget(title);
        top->addStretch();
        top->addWidget(browse);
        top->addWidget(import);
        top->addWidget(create);
        layout->addLayout(top);
        layout->addWidget(search);
    }
    return header;
}

QWidget* Library::buildDetails()
{
    const bool cards = m_kind == LayoutKind::Cards;
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(24, 14, 24, 16);
    layout->setSpacing(14);

    auto* back = button(cards ? tr("‹  My Modpacks") : tr("‹  Library"), "bfBack", page);
    connect(back, &QPushButton::clicked, this, &Library::showLibrary);
    layout->addWidget(back, 0, Qt::AlignLeft);

    auto* banner = new QWidget(page);
    banner->setObjectName(QStringLiteral("bfBanner"));
    banner->setAttribute(Qt::WA_StyledBackground);
    auto* bannerLayout = new QHBoxLayout(banner);
    bannerLayout->setContentsMargins(16, 16, 16, 16);
    bannerLayout->setSpacing(18);
    m_art = new QLabel(banner);
    m_art->setFixedSize(cards ? 128 : 96, cards ? 128 : 96);
    bannerLayout->addWidget(m_art);

    auto* text = new QVBoxLayout;
    text->setSpacing(6);
    m_name = new QLabel(banner);
    m_name->setObjectName(QStringLiteral("bfTitle"));
    m_name->setWordWrap(true);
    m_info = new QLabel(banner);
    m_info->setObjectName(QStringLiteral("bfMuted"));
    text->addStretch();
    text->addWidget(m_name);
    text->addWidget(m_info);

    m_play = button(tr("Play"), "bfPrimary", banner);
    m_play->setMinimumWidth(130);
    connect(m_play, &QPushButton::clicked, this, [this] { playOrStop(m_open); });
    auto* more = button(QStringLiteral("⋮"), "bfSecondary", banner);
    more->setToolTip(tr("More options"));
    more->setAccessibleName(tr("More options"));
    connect(more, &QPushButton::clicked, this, [this, more] { showMenu(m_open, more->mapToGlobal(QPoint(0, more->height() + 4))); });

    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    buttons->addWidget(m_play);
    buttons->addWidget(more);
    if (cards) {
        // play sits under the name
        buttons->addStretch();
        text->addSpacing(8);
        text->addLayout(buttons);
        text->addStretch();
        bannerLayout->addLayout(text, 1);
    } else {
        // play sits at the far right
        text->addStretch();
        bannerLayout->addLayout(text, 1);
        bannerLayout->addLayout(buttons);
    }
    layout->addWidget(banner);

    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    m_modsTitle = new QLabel(page);
    m_modsTitle->setObjectName(QStringLiteral("bfSection"));
    m_modSearch = new QLineEdit(page);
    m_modSearch->setObjectName(QStringLiteral("bfSearch"));
    m_modSearch->setPlaceholderText(tr("Search installed mods"));
    m_modSearch->setClearButtonEnabled(true);
    connect(m_modSearch, &QLineEdit::textChanged, this, [this](const QString& filter) { m_mods->setFilter(filter); });
    m_mods = new ModList(page);
    m_mods->setObjectName(QStringLiteral("bfMods"));
    connect(m_mods, &ModList::listChanged, this, &Library::updateModsTitle);
    m_filter = button(tr("Filter"), "bfFilter", page);
    m_filter->setCheckable(true);
    connect(m_filter, &QPushButton::clicked, this, &Library::showFilterMenu);
    auto* icons = new QComboBox(page);
    icons->setAccessibleName(tr("Mod icon size"));
    icons->setToolTip(tr("Mod icon size"));
    icons->addItem(tr("Large icons"), int(ModList::LargeIcons));
    icons->addItem(tr("Small icons"), int(ModList::SmallIcons));
    icons->addItem(tr("No icons"), int(ModList::NoIcons));
    icons->setCurrentIndex(icons->findData(int(m_mods->iconMode())));
    connect(icons, &QComboBox::currentIndexChanged, this,
            [this, icons] { m_mods->setIconMode(ModList::IconSize(icons->currentData().toInt())); });
    auto* folder = button(tr("Open Folder"), "bfSecondary", page);
    connect(folder, &QPushButton::clicked, this, [this] { trigger("actionViewSelectedInstFolder"); });
    auto* add = button(cards ? tr("Add More Content") : tr("Install content"), "bfPrimary", page);
    connect(add, &QPushButton::clicked, this, [this] {
        trigger("actionEditInstance");
        // the instance window has the mod browser; go straight to its Mods page
        QTimer::singleShot(200, this, [] {
            for (auto* window : QApplication::topLevelWidgets()) {
                if (!window->inherits("InstanceWindow") || !window->isVisible() || !window->isActiveWindow()) {
                    continue;
                }
                for (auto* list : window->findChildren<QListView*>()) {
                    for (int i = 0; list->model() && i < list->model()->rowCount(); ++i) {
                        if (list->model()->index(i, 0).data().toString() == QLatin1String("Mods")) {
                            list->setCurrentIndex(list->model()->index(i, 0));
                        }
                    }
                }
            }
        });
    });
    row->addWidget(m_modsTitle);
    row->addStretch();
    row->addWidget(folder);
    row->addWidget(add);
    layout->addLayout(row);

    auto* tools = new QHBoxLayout;
    tools->setSpacing(8);
    tools->addWidget(m_modSearch, 1);
    tools->addWidget(m_filter);
    tools->addWidget(icons);
    layout->addLayout(tools);

    layout->addWidget(m_mods, 1);
    return page;
}

void Library::showLibrary()
{
    m_open = QPersistentModelIndex();
    m_stack->setCurrentIndex(0);
    m_grid->setFocus();
}

void Library::openPack(const QModelIndex& index)
{
    m_grid->select(index);
    m_open = index;
    m_modSearch->clear();
    auto view = m_mods->view();
    view.show = ModList::ShowAll;
    view.sources = ModList::AllSources;
    m_mods->setView(view);
    refreshDetails();
    refreshMods();
    m_stack->setCurrentIndex(1);
}

void Library::refreshDetails()
{
    if (!m_open.isValid()) {
        if (m_stack->currentIndex() == 1) {
            showLibrary();
        }
        return;
    }
    const bool running = m_grid->isRunning(m_open);
    m_name->setText(m_open.data().toString());
    m_info->setText(running ? tr("Running") : readPackInfo(m_open.data(Qt::ToolTipRole).toString()).summary());
    m_art->setPixmap(packArt(qvariant_cast<QIcon>(m_open.data(Qt::DecorationRole)), m_art->width(), devicePixelRatioF()));
    m_play->setText(running ? tr("Stop") : tr("Play"));
}

void Library::refreshMods()
{
    const QString root = m_open.data(Qt::ToolTipRole).toString();
    // same rule as the launcher: "minecraft" if it exists, otherwise ".minecraft"
    QDir mods(root + QStringLiteral("/minecraft"));
    if (!mods.exists()) {
        mods.setPath(root + QStringLiteral("/.minecraft"));
    }
    mods.setPath(mods.filePath(QStringLiteral("mods")));

    m_mods->showFolder(mods.path());
}

void Library::updateModsTitle()
{
    const int total = m_mods->count(), visible = m_mods->visibleCount();
    m_modsTitle->setText(total == 0         ? tr("No mods installed")
                         : visible == total ? tr("Mods (%1)").arg(total)
                                            : tr("Mods (%1 of %2)").arg(visible).arg(total));
    // the button stays lit while a filter hides mods
    m_filter->setChecked(m_mods->view().filters());
}

void Library::showFilterMenu()
{
    // a popup of real controls, so that several can be changed before it closes
    auto* popup = new QFrame(this, Qt::Popup);
    popup->setObjectName(QStringLiteral("bfPopup"));
    popup->setAttribute(Qt::WA_DeleteOnClose);
    auto* layout = new QVBoxLayout(popup);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(7);
    const auto view = m_mods->view();

    auto heading = [&](const QString& text) {
        auto* label = new QLabel(text, popup);
        label->setObjectName(QStringLiteral("bfPopupHeading"));
        layout->addWidget(label);
    };
    auto radios = [&](const QList<std::pair<QString, int>>& options, int current) {
        auto* group = new QButtonGroup(popup);
        for (const auto& [text, id] : options) {
            auto* radio = new QRadioButton(text, popup);
            group->addButton(radio, id);
            radio->setChecked(id == current);
            layout->addWidget(radio);
        }
        return group;
    };

    heading(tr("Show"));
    auto* show = radios({ { tr("All mods"), ModList::ShowAll }, { tr("Enabled only"), ModList::ShowEnabled }, { tr("Disabled only"), ModList::ShowDisabled } },
                        view.show);
    heading(tr("Added from"));
    QList<std::pair<QCheckBox*, int>> sources;
    for (const auto& [text, id] : QList<std::pair<QString, int>>{ { QStringLiteral("CurseForge"), ModList::CurseForge },
                                                                  { QStringLiteral("Modrinth"), ModList::Modrinth },
                                                                  { tr("Somewhere else"), ModList::OtherSource } }) {
        auto* box = new QCheckBox(text, popup);
        box->setChecked(view.sources & id);
        layout->addWidget(box);
        sources.append({ box, id });
    }
    heading(tr("Sort by"));
    auto* sort = radios({ { tr("Name"), ModList::ByName }, { tr("Newest first"), ModList::ByNewest }, { tr("Largest first"), ModList::BySize } }, view.sort);
    auto* last = new QCheckBox(tr("Move disabled mods to the bottom"), popup);
    last->setChecked(view.disabledLast);
    layout->addSpacing(5);
    layout->addWidget(last);
    layout->addSpacing(5);
    auto* reset = button(tr("Clear filters"), "bfSecondary", popup);
    layout->addWidget(reset);

    auto update = [this, show, sort, last, sources] {
        ModList::View changed;
        changed.show = ModList::Show(show->checkedId());
        changed.sort = ModList::SortBy(sort->checkedId());
        changed.disabledLast = last->isChecked();
        changed.sources = 0;
        for (const auto& [box, id] : sources) {
            changed.sources |= box->isChecked() ? id : 0;
        }
        m_mods->setView(changed);
    };
    for (auto* control : popup->findChildren<QAbstractButton*>()) {
        if (control != reset) {
            connect(control, &QAbstractButton::clicked, this, update);
        }
    }
    connect(reset, &QPushButton::clicked, this, [show, sources, update] {
        show->button(ModList::ShowAll)->setChecked(true);
        for (const auto& [box, id] : sources) {
            box->setChecked(true);
        }
        update();
    });
    // the click flipped the button; show the real state again
    updateModsTitle();
    popup->adjustSize();
    popup->move(m_filter->mapToGlobal(QPoint(m_filter->width() - popup->width(), m_filter->height() + 4)));
    popup->show();
}

void Library::playOrStop(const QModelIndex& index)
{
    if (!index.isValid()) {
        return;
    }
    m_grid->select(index);
    trigger(m_grid->isRunning(index) ? "actionKillInstance" : "actionLaunchInstance");
}

void Library::rename(const QModelIndex& index)
{
    const QString old = index.data().toString();
    const QString name = QInputDialog::getText(this, tr("Rename"), tr("Name:"), QLineEdit::Normal, old).trimmed();
    if (name.isEmpty() || name == old) {
        return;
    }
    // the name label's signal runs the launcher's full rename, including its folder prompt
    auto* label = m_window->findChild<QWidget*>(QStringLiteral("nameLabel"));
    if (!label || !QMetaObject::invokeMethod(label, "textChanged", Q_ARG(QString, name))) {
        m_view->model()->setData(index, name, Qt::EditRole);
    }
}

void Library::showMenu(const QModelIndex& index, const QPoint& globalPos)
{
    if (!index.isValid()) {
        return;
    }
    m_grid->select(index);
    const QPersistentModelIndex target = index;
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto add = [this, menu](const char* name) {
        if (auto* found = action(name)) {
            menu->addAction(found);
        }
    };
    add("actionLaunchInstance");
    add("actionKillInstance");
    menu->addSeparator();
    add("actionEditInstance");
    menu->addAction(tr("Rename"), this, [this, target] { rename(target); });
    add("actionChangeInstIcon");
    add("actionChangeInstGroup");
    add("actionViewSelectedInstFolder");
    menu->addSeparator();
    auto* exports = menu->addMenu(tr("Export As"));
    const QList<std::pair<const char*, QString>> formats{ { "actionExportInstanceFlamePack", tr("CurseForge modpack (.zip)") },
                                                          { "actionExportInstanceMrPack", tr("Modrinth modpack (.mrpack)") },
                                                          { "actionExportInstanceZip", tr("Prism Launcher backup (.zip)") } };
    for (const auto& [name, text] : formats) {
        if (auto* found = action(name)) {
            connect(exports->addAction(text), &QAction::triggered, found, &QAction::trigger);
        }
    }
    add("actionCopyInstance");
    add("actionCreateInstanceShortcut");
    menu->addSeparator();
    add("actionDeleteInstance");
    menu->popup(globalPos);
}

/// Selects a page of the launcher's "New Instance" window. Returns false while the window isn't there yet.
static bool selectNewInstancePage(const QStringList& pages)
{
    for (auto* dialog : QApplication::topLevelWidgets()) {
        if (!dialog->inherits("NewInstanceDialog") || !dialog->isVisible()) {
            continue;
        }
        for (auto* list : dialog->findChildren<QListView*>()) {
            if (!list->model()) {
                continue;
            }
            for (const auto& page : pages) {
                for (int i = 0; i < list->model()->rowCount(); ++i) {
                    const auto row = list->model()->index(i, 0);
                    if (row.data().toString() == page) {
                        list->setCurrentIndex(row);
                        return true;
                    }
                }
            }
        }
        return true;
    }
    return false;
}

void Library::addInstance(const QStringList& pages)
{
    if (!pages.isEmpty()) {
        // the window blocks until it closes, so its page is picked from a timer
        auto* timer = new QTimer(this);
        timer->setInterval(20);
        auto tries = std::make_shared<int>(0);
        connect(timer, &QTimer::timeout, this, [timer, tries, pages] {
            if (selectNewInstancePage(pages) || ++*tries > 100) {
                timer->deleteLater();
            }
        });
        timer->start();
    }
    trigger("actionAddInstance");
}
