// SPDX-License-Identifier: GPL-3.0-only
// A Qt style plugin. Qt loads it from the launcher's "styles" folder when a theme's
// theme.json asks for one of its names in "widgets". The launcher itself isn't changed.
#include <QProxyStyle>
#include <QStyleFactory>
#include <QStylePlugin>
#include <QTimer>

#include "Library.h"

class BlackForgeStyle : public QProxyStyle {
    Q_OBJECT
   public:
    explicit BlackForgeStyle(LayoutKind kind) : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion"))), m_kind(kind) {}

    using QProxyStyle::polish;
    using QProxyStyle::unpolish;

    void polish(QWidget* widget) override
    {
        QProxyStyle::polish(widget);
        auto* window = qobject_cast<QMainWindow*>(widget);
        if (!window || m_window || window->objectName() != QLatin1String("MainWindow")) {
            return;
        }
        m_window = window;
        // wait until the launcher has finished setting the window up
        QTimer::singleShot(0, this, [this] {
            if (m_window && !m_library) {
                m_library = Library::attach(m_window, m_kind);
            }
        });
    }

    void unpolish(QWidget* widget) override
    {
        if (widget == m_window) {
            // Setting a stylesheet also unpolishes; the layout is only undone when this style is destroyed.
            m_window.clear();
        }
        QProxyStyle::unpolish(widget);
    }

    ~BlackForgeStyle() override
    {
        if (m_library) {
            m_library->detach();
        }
    }

   private:
    LayoutKind m_kind;
    QPointer<QMainWindow> m_window;
    QPointer<Library> m_library;
};

class BlackForgePlugin : public QStylePlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QStyleFactoryInterface_iid FILE "blackforge.json")
   public:
    QStyle* create(const QString& key) override
    {
        if (key.compare(QLatin1String("BlackForge-Cards-Base"), Qt::CaseInsensitive) == 0) {
            return new BlackForgeStyle(LayoutKind::Cards);
        }
        if (key.compare(QLatin1String("BlackForge-Library-Base"), Qt::CaseInsensitive) == 0) {
            return new BlackForgeStyle(LayoutKind::Library);
        }
        return nullptr;
    }
};

#include "Plugin.moc"
