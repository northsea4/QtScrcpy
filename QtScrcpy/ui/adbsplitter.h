#ifndef ADBSPLITTER_H
#define ADBSPLITTER_H

#include <QSplitter>
#include <QSplitterHandle>
#include <QString>

class QEvent;
class QMouseEvent;
class QPaintEvent;
#if (QT_VERSION >= QT_VERSION_CHECK(6, 0, 0))
class QEnterEvent;
#endif

class AdbSplitterHandle : public QSplitterHandle
{
    Q_OBJECT

public:
    explicit AdbSplitterHandle(Qt::Orientation orientation, QSplitter *parent = nullptr);

    QSize sizeHint() const override;

signals:
    void doubleClicked();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
#if (QT_VERSION >= QT_VERSION_CHECK(6, 0, 0))
    void enterEvent(QEnterEvent *event) override;
#else
    void enterEvent(QEvent *event) override;
#endif
    void leaveEvent(QEvent *event) override;

private:
    bool m_hovered;
};

class AdbSplitter : public QSplitter
{
    Q_OBJECT

public:
    explicit AdbSplitter(QWidget *parent = nullptr);
    explicit AdbSplitter(Qt::Orientation orientation, QWidget *parent = nullptr);

    void setHandleToolTip(const QString &toolTip);
    QString handleToolTip() const;

signals:
    void handleDoubleClicked();

protected:
    QSplitterHandle *createHandle() override;

private:
    void initSplitter();
    QString m_handleToolTip;
};

#endif // ADBSPLITTER_H
