#include <QObject>
#include <QSize>
#include <QWidget>
#include <QtTest>

class GuiSmokeTest : public QObject {
    Q_OBJECT

private slots:
    void widgetKeepsRequestedSize() {
        QWidget widget;
        widget.resize(200, 100);
        QCOMPARE(widget.size(), QSize(200, 100));
    }
};

QTEST_MAIN(GuiSmokeTest)

#include "gui_smoke_test.moc"
