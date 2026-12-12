#include "theme.h"

#include <QApplication>
#include <QColor>
#include <QPalette>
#include <QSettings>
#include <QStyle>

namespace {

constexpr auto AppearanceSetting = "appearance/theme";

QPalette paletteFor(ThemeController::Appearance appearance)
{
    const bool dark = appearance == ThemeController::Appearance::Dark;
    const QColor window = dark ? QColor(34, 37, 43) : QColor(242, 244, 247);
    const QColor base = dark ? QColor(24, 26, 31) : QColor(255, 255, 255);
    const QColor alternateBase = dark ? QColor(42, 46, 54) : QColor(231, 235, 240);
    const QColor text = dark ? QColor(235, 238, 243) : QColor(30, 34, 40);
    const QColor button = dark ? QColor(49, 54, 63) : QColor(229, 233, 238);
    const QColor buttonText = dark ? QColor(235, 238, 243) : QColor(30, 34, 40);
    const QColor highlight = dark ? QColor(55, 119, 181) : QColor(39, 107, 190);
    const QColor disabledText = dark ? QColor(133, 139, 149) : QColor(135, 141, 149);

    QPalette palette;
    for (const QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive}) {
        palette.setColor(group, QPalette::Window, window);
        palette.setColor(group, QPalette::WindowText, text);
        palette.setColor(group, QPalette::Base, base);
        palette.setColor(group, QPalette::AlternateBase, alternateBase);
        palette.setColor(group, QPalette::ToolTipBase, dark ? QColor(245, 246, 248) : QColor(30, 34, 40));
        palette.setColor(group, QPalette::ToolTipText, dark ? QColor(30, 34, 40) : QColor(255, 255, 255));
        palette.setColor(group, QPalette::Text, text);
        palette.setColor(group, QPalette::Button, button);
        palette.setColor(group, QPalette::ButtonText, buttonText);
        palette.setColor(group, QPalette::BrightText, QColor(255, 70, 70));
        palette.setColor(group, QPalette::Link, dark ? QColor(125, 183, 245) : QColor(25, 91, 174));
        palette.setColor(group, QPalette::LinkVisited, dark ? QColor(191, 157, 235) : QColor(105, 65, 155));
        palette.setColor(group, QPalette::Highlight, highlight);
        palette.setColor(group, QPalette::HighlightedText, QColor(255, 255, 255));
        palette.setColor(group, QPalette::Light, dark ? QColor(83, 89, 99) : QColor(255, 255, 255));
        palette.setColor(group, QPalette::Midlight, dark ? QColor(65, 71, 81) : QColor(220, 224, 229));
        palette.setColor(group, QPalette::Mid, dark ? QColor(92, 99, 110) : QColor(181, 188, 197));
        palette.setColor(group, QPalette::Dark, dark ? QColor(16, 18, 22) : QColor(104, 111, 121));
        palette.setColor(group, QPalette::Shadow, dark ? QColor(8, 9, 11) : QColor(60, 64, 70));
        palette.setColor(group, QPalette::PlaceholderText, dark ? QColor(145, 151, 161) : QColor(120, 126, 134));
    }
    palette.setColor(QPalette::Disabled, QPalette::Window, window);
    palette.setColor(QPalette::Disabled, QPalette::WindowText, disabledText);
    palette.setColor(QPalette::Disabled, QPalette::Base, alternateBase);
    palette.setColor(QPalette::Disabled, QPalette::AlternateBase, alternateBase);
    palette.setColor(QPalette::Disabled, QPalette::Text, disabledText);
    palette.setColor(QPalette::Disabled, QPalette::Button, button);
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, disabledText);
    palette.setColor(QPalette::Disabled, QPalette::PlaceholderText, disabledText);
    palette.setColor(QPalette::Disabled, QPalette::Highlight, alternateBase);
    palette.setColor(QPalette::Disabled, QPalette::HighlightedText, disabledText);
    return palette;
}

} // namespace

ThemeController::ThemeController(QApplication &application, QSettings &settings, QObject *parent)
    : QObject(parent),
      m_application(application),
      m_settings(settings),
      m_systemStyleName(application.style()->objectName())
{
    if (m_systemStyleName.isEmpty()) {
        m_systemStyleName = QStringLiteral("Fusion");
    }

    const QString storedAppearance = m_settings.value(QLatin1String(AppearanceSetting), QStringLiteral("system")).toString();
    if (storedAppearance == QStringLiteral("light")) {
        m_appearance = Appearance::Light;
    } else if (storedAppearance == QStringLiteral("dark")) {
        m_appearance = Appearance::Dark;
    } else {
        m_appearance = Appearance::System;
        if (storedAppearance != QStringLiteral("system")) {
            m_settings.setValue(QLatin1String(AppearanceSetting), QStringLiteral("system"));
        }
    }
    applyAppearance();
}

ThemeController::Appearance ThemeController::appearance() const
{
    return m_appearance;
}

void ThemeController::setAppearance(Appearance appearance)
{
    if (appearance != Appearance::System && appearance != Appearance::Light && appearance != Appearance::Dark) {
        appearance = Appearance::System;
    }
    if (m_appearance == appearance) {
        return;
    }

    m_appearance = appearance;
    applyAppearance();
    m_settings.setValue(QLatin1String(AppearanceSetting), appearanceName(m_appearance));
    m_settings.sync();
    emit appearanceChanged(m_appearance);
}

void ThemeController::applyAppearance()
{
    if (m_appearance == Appearance::System) {
        m_application.setStyle(m_systemStyleName);
        return;
    }

    m_application.setStyle(QStringLiteral("Fusion"));
    m_application.setPalette(paletteFor(m_appearance));
}

QString ThemeController::appearanceName(Appearance appearance)
{
    switch (appearance) {
    case Appearance::Light:
        return QStringLiteral("light");
    case Appearance::Dark:
        return QStringLiteral("dark");
    case Appearance::System:
    default:
        return QStringLiteral("system");
    }
}