#pragma once

#include <QString>

class QAbstractButton;
class QDialogButtonBox;
class QProgressDialog;

enum class ButtonIcon {
    AddTrack,
    NewChunk,
    OpenFile,
    ExportPng,
    ExportPdf,
    Confirm,
    Cancel,
    Repeat
};

void configureButton(QAbstractButton *button, ButtonIcon icon, const QString &tooltip,
                     const QString &accessibleName = {});
void configureDialogButtons(QDialogButtonBox *buttons, const QString &confirmTooltip);
void configureProgressDialogCancelButton(QProgressDialog *dialog);