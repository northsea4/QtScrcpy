#ifndef STYLEDMESSAGEBOX_H
#define STYLEDMESSAGEBOX_H

#include <QDialog>
#include <QMessageBox>
#include <QString>

class QLabel;
class QPushButton;
class QShowEvent;

class StyledMessageBox : public QDialog
{
    Q_OBJECT

public:
    enum IconType
    {
        Information,
        Warning,
        Critical,
        Question
    };

    explicit StyledMessageBox(
        IconType iconType,
        const QString &windowTitle,
        const QString &heading,
        const QString &body,
        QMessageBox::StandardButtons buttons = QMessageBox::Ok,
        QMessageBox::StandardButton defaultButton = QMessageBox::NoButton,
        QWidget *parent = nullptr);

    QMessageBox::StandardButton clickedStandardButton() const;

    static QMessageBox::StandardButton information(
        QWidget *parent,
        const QString &title,
        const QString &text,
        QMessageBox::StandardButtons buttons = QMessageBox::Ok,
        QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);

    static QMessageBox::StandardButton warning(
        QWidget *parent,
        const QString &title,
        const QString &text,
        QMessageBox::StandardButtons buttons = QMessageBox::Ok,
        QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);

    static QMessageBox::StandardButton critical(
        QWidget *parent,
        const QString &title,
        const QString &text,
        QMessageBox::StandardButtons buttons = QMessageBox::Ok,
        QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);

    static QMessageBox::StandardButton question(
        QWidget *parent,
        const QString &title,
        const QString &text,
        QMessageBox::StandardButtons buttons = QMessageBox::Yes | QMessageBox::No,
        QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);

    static QMessageBox::StandardButton execMessage(
        QWidget *parent,
        IconType iconType,
        const QString &windowTitle,
        const QString &heading,
        const QString &body,
        QMessageBox::StandardButtons buttons = QMessageBox::Ok,
        QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void updateThemeVisuals();
    QString buttonText(QMessageBox::StandardButton button) const;

private:
    IconType m_iconType;
    QLabel *m_iconBadgeLabel;
    QMessageBox::StandardButton m_clickedButton;
    bool m_chromeApplied;
};

#endif // STYLEDMESSAGEBOX_H
