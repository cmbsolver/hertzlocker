#include "buttonicons.h"

#include <QAbstractButton>
#include <QColor>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFont>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QObject>
#include <QProgressDialog>
#include <QPushButton>

namespace {

constexpr int IconPixels = 24;

void paintIcon(QPainter &painter, ButtonIcon icon, const QColor &color)
{
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));

    switch (icon) {
    case ButtonIcon::AddTrack:
        painter.drawRoundedRect(QRectF(3.0, 5.0, 11.0, 5.0), 1.0, 1.0);
        painter.drawRoundedRect(QRectF(3.0, 14.0, 11.0, 5.0), 1.0, 1.0);
        painter.drawLine(QPointF(19.0, 8.0), QPointF(19.0, 18.0));
        painter.drawLine(QPointF(14.0, 13.0), QPointF(24.0, 13.0));
        break;
    case ButtonIcon::NewChunk: {
        painter.drawLine(QPointF(3.0, 19.0), QPointF(21.0, 19.0));
        painter.drawRoundedRect(QRectF(6.0, 4.0, 12.0, 15.0), 1.5, 1.5);
        QPainterPath waveform;
        waveform.moveTo(8.0, 12.0);
        waveform.lineTo(10.0, 12.0);
        waveform.lineTo(11.0, 8.5);
        waveform.lineTo(13.0, 15.5);
        waveform.lineTo(15.0, 10.0);
        waveform.lineTo(16.0, 12.0);
        painter.drawPath(waveform);
        break;
    }
    case ButtonIcon::OpenFile: {
        QPainterPath folder;
        folder.moveTo(3.0, 7.0);
        folder.lineTo(10.0, 7.0);
        folder.lineTo(12.0, 10.0);
        folder.lineTo(21.0, 10.0);
        folder.lineTo(19.0, 19.0);
        folder.lineTo(4.0, 19.0);
        folder.closeSubpath();
        painter.drawPath(folder);
        painter.drawLine(QPointF(12.0, 3.0), QPointF(12.0, 14.0));
        painter.drawLine(QPointF(8.5, 10.5), QPointF(12.0, 14.0));
        painter.drawLine(QPointF(15.5, 10.5), QPointF(12.0, 14.0));
        break;
    }
    case ButtonIcon::ExportPng:
        painter.drawRoundedRect(QRectF(3.0, 4.0, 18.0, 16.0), 1.5, 1.5);
        painter.drawEllipse(QRectF(15.0, 7.0, 3.0, 3.0));
        painter.drawLine(QPointF(5.0, 17.0), QPointF(10.0, 12.0));
        painter.drawLine(QPointF(10.0, 12.0), QPointF(13.0, 15.0));
        painter.drawLine(QPointF(13.0, 15.0), QPointF(16.0, 12.0));
        painter.drawLine(QPointF(16.0, 12.0), QPointF(19.0, 15.0));
        break;
    case ButtonIcon::ExportPdf: {
        QPainterPath page;
        page.moveTo(6.0, 3.0);
        page.lineTo(15.0, 3.0);
        page.lineTo(20.0, 8.0);
        page.lineTo(20.0, 21.0);
        page.lineTo(6.0, 21.0);
        page.closeSubpath();
        painter.drawPath(page);
        painter.drawLine(QPointF(15.0, 3.0), QPointF(15.0, 8.0));
        painter.drawLine(QPointF(15.0, 8.0), QPointF(20.0, 8.0));
        painter.setFont(QFont(QStringLiteral("Sans Serif"), 6, QFont::Bold));
        painter.drawText(QRectF(7.0, 11.0, 12.0, 8.0), Qt::AlignCenter, QStringLiteral("PDF"));
        break;
    }
    case ButtonIcon::Confirm: {
        painter.drawEllipse(QRectF(3.0, 3.0, 18.0, 18.0));
        QPainterPath check;
        check.moveTo(7.5, 12.0);
        check.lineTo(10.5, 15.0);
        check.lineTo(17.0, 8.5);
        painter.drawPath(check);
        break;
    }
    case ButtonIcon::Cancel:
        painter.drawEllipse(QRectF(3.0, 3.0, 18.0, 18.0));
        painter.drawLine(QPointF(8.5, 8.5), QPointF(15.5, 15.5));
        painter.drawLine(QPointF(15.5, 8.5), QPointF(8.5, 15.5));
        break;
    case ButtonIcon::Repeat:
        painter.drawArc(QRectF(4.0, 5.0, 15.0, 15.0), 35 * 16, 215 * 16);
        painter.drawLine(QPointF(17.0, 4.0), QPointF(21.0, 5.0));
        painter.drawLine(QPointF(21.0, 5.0), QPointF(20.0, 9.0));
        painter.drawArc(QRectF(5.0, 4.0, 15.0, 15.0), 215 * 16, 215 * 16);
        painter.drawLine(QPointF(7.0, 20.0), QPointF(3.0, 19.0));
        painter.drawLine(QPointF(3.0, 19.0), QPointF(4.0, 15.0));
        break;
    }
}

QPixmap createPixmap(ButtonIcon icon, const QColor &color)
{
    QPixmap pixmap(IconPixels, IconPixels);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    paintIcon(painter, icon, color);
    return pixmap;
}

QIcon createIcon(ButtonIcon icon, const QPalette &palette)
{
    QIcon result;
    result.addPixmap(createPixmap(icon, palette.color(QPalette::ButtonText)), QIcon::Normal);
    result.addPixmap(createPixmap(icon, palette.color(QPalette::Disabled, QPalette::ButtonText)), QIcon::Disabled);
    return result;
}

class PaletteIconUpdater final : public QObject {
public:
    PaletteIconUpdater(QAbstractButton *button, ButtonIcon icon)
        : QObject(button), m_button(button), m_icon(icon)
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_button
            && (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange
                || event->type() == QEvent::StyleChange)) {
            m_button->setIcon(createIcon(m_icon, m_button->palette()));
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QAbstractButton *m_button;
    ButtonIcon m_icon;
};

} // namespace

void configureButton(QAbstractButton *button, ButtonIcon icon, const QString &tooltip, const QString &accessibleName)
{
    if (!button) {
        return;
    }
    button->setIcon(createIcon(icon, button->palette()));
    button->setIconSize(QSize(20, 20));
    button->setToolTip(tooltip);
    button->setAccessibleName(accessibleName.isEmpty() ? button->text() : accessibleName);
    button->installEventFilter(new PaletteIconUpdater(button, icon));
}

void configureDialogButtons(QDialogButtonBox *buttons, const QString &confirmTooltip)
{
    if (!buttons) {
        return;
    }
    configureButton(buttons->button(QDialogButtonBox::Ok), ButtonIcon::Confirm, confirmTooltip,
                    QStringLiteral("OK"));
    configureButton(buttons->button(QDialogButtonBox::Cancel), ButtonIcon::Cancel,
                    QStringLiteral("Discard changes and close this dialog"), QStringLiteral("Cancel"));
}

void configureProgressDialogCancelButton(QProgressDialog *dialog)
{
    if (!dialog) {
        return;
    }
    auto *button = new QPushButton(QStringLiteral("Cancel"), dialog);
    button->setObjectName(QStringLiteral("progressCancelButton"));
    configureButton(button, ButtonIcon::Cancel, QStringLiteral("Cancel this operation"), QStringLiteral("Cancel"));
    dialog->setCancelButton(button);
}