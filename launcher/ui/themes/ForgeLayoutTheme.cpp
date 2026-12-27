// SPDX-License-Identifier: GPL-3.0-only
#include "ForgeLayoutTheme.h"

#include <QFile>
#include <QObject>

QString ForgeLayoutTheme::id()
{
    return "forge-layout";
}

QString ForgeLayoutTheme::name()
{
    return QObject::tr("Forge Layout");
}

QString ForgeLayoutTheme::tooltip()
{
    return "";
}

bool ForgeLayoutTheme::hasStyleSheet()
{
    return true;
}

QString ForgeLayoutTheme::appStyleSheet()
{
    QFile file(":/themes/forge_layout/themeStyle.css");
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(file.readAll());
}

QPalette ForgeLayoutTheme::colorScheme()
{
    QPalette palette;
    palette.setColor(QPalette::Window, QColor(0x2a, 0x2a, 0x2a));
    palette.setColor(QPalette::WindowText, QColor(0xf0, 0xf0, 0xf0));
    palette.setColor(QPalette::Base, QColor(0x1c, 0x1c, 0x1c));
    palette.setColor(QPalette::AlternateBase, QColor(0x23, 0x23, 0x23));
    palette.setColor(QPalette::ToolTipBase, QColor(0x33, 0x33, 0x33));
    palette.setColor(QPalette::ToolTipText, QColor(0xf0, 0xf0, 0xf0));
    palette.setColor(QPalette::Text, QColor(0xf0, 0xf0, 0xf0));
    palette.setColor(QPalette::Button, QColor(0x38, 0x38, 0x38));
    palette.setColor(QPalette::ButtonText, QColor(0xf0, 0xf0, 0xf0));
    palette.setColor(QPalette::BrightText, QColor(0xff, 0x7a, 0x4d));
    palette.setColor(QPalette::Link, QColor(0xff, 0x8a, 0x5c));
    palette.setColor(QPalette::Highlight, QColor(0xf1, 0x64, 0x36));
    palette.setColor(QPalette::HighlightedText, QColor(0x14, 0x14, 0x14));
    palette.setColor(QPalette::PlaceholderText, QColor(0x90, 0x90, 0x90));
    return fadeInactive(palette, fadeAmount(), fadeColor());
}

double ForgeLayoutTheme::fadeAmount()
{
    return 0.5;
}

QColor ForgeLayoutTheme::fadeColor()
{
    return QColor(0x2a, 0x2a, 0x2a);
}

LogColors ForgeLayoutTheme::logColorScheme()
{
    LogColors colors = defaultLogColors(colorScheme());
    colors.foreground[MessageLevel::Launcher] = QColor(0xc9, 0xa2, 0xff);
    colors.foreground[MessageLevel::Debug] = QColor(0x7f, 0xd1, 0x8b);
    colors.foreground[MessageLevel::Warning] = QColor(0xff, 0xc0, 0x4d);
    colors.foreground[MessageLevel::Error] = QColor(0xff, 0x6b, 0x6b);
    colors.foreground[MessageLevel::Fatal] = QColor(0xff, 0x6b, 0x6b);
    return colors;
}

QStringList ForgeLayoutTheme::searchPaths()
{
    return { ":/themes/forge_layout" };
}
