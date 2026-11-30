#include "core_version.hpp"

#include <QObject>
#include <QtTest>

#include <cstdint>

class AppCoreSmokeTest : public QObject {
    Q_OBJECT

private slots:
    void reportsCoreVersionOne() {
        const auto result = plotview::core_version();
        QVERIFY(result.has_value());
        QCOMPARE(*result, std::uint32_t{1});
    }
};

QTEST_APPLESS_MAIN(AppCoreSmokeTest)

#include "app_core_smoke_test.moc"
