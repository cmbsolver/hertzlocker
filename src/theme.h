#pragma once

#include <QObject>
#include <QString>

class QApplication;
class QSettings;

class ThemeController final : public QObject {
    Q_OBJECT

public:
    enum class Appearance {
        System,
        Light,
        Dark
    };
    Q_ENUM(Appearance)

    ThemeController(QApplication &application, QSettings &settings, QObject *parent = nullptr);

    Appearance appearance() const;
    void setAppearance(Appearance appearance);

signals:
    void appearanceChanged(ThemeController::Appearance appearance);

private:
    void applyAppearance();
    static QString appearanceName(Appearance appearance);

    QApplication &m_application;
    QSettings &m_settings;
    QString m_systemStyleName;
    Appearance m_appearance = Appearance::System;
};