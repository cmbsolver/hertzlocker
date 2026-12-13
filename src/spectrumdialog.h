#pragma once

#include "spectrum.h"

#include <QDialog>

class QLabel;
class QWidget;

class SpectrumDialog final : public QDialog {
    Q_OBJECT

public:
    explicit SpectrumDialog(QWidget *parent = nullptr);

    bool analyzeFile(const QString &path);
    const SpectrumData &spectrum() const;
    QString loadedFilePath() const;

private:
    void chooseFile();

    QWidget *m_plot = nullptr;
    QLabel *m_info = nullptr;
    QLabel *m_status = nullptr;
    SpectrumData m_spectrum;
    QString m_loadedFilePath;
};