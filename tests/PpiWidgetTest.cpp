#include <gtest/gtest.h>

#include <QApplication>
#include <QElapsedTimer>
#include <QImage>

#include <memory>

#include "app/PpiWidget.h"
#include "app/RadarEngine.h"
#include "core/Simulator.h"

namespace {

// Renders the scope repeatedly for `ms` and reports whether the picture changed.
bool pictureChanges(PpiWidget& scope, int ms) {
    const QImage first = scope.grab().toImage();
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < ms) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        if (scope.grab().toImage() != first) {
            return true;
        }
    }
    return false;
}

}  // namespace

TEST(PpiWidget, UnacknowledgedAlertKeepsPulsingWhileFrozen) {
    RadarEngine engine([] {
        return std::make_unique<radar::Simulator>(radar::RadarParams{}, radar::defaultScenario(),
                                                  2026u);
    });
    PpiWidget scope(engine);
    scope.resize(600, 600);
    scope.show();
    engine.fastForward(60.0);
    engine.setPaused(true);
    ASSERT_GT(engine.alerts().unacknowledgedCount(), 0);

    int paints = 0;
    struct PaintCounter : QObject {
        int& count;
        explicit PaintCounter(int& c) : count(c) {}
        bool eventFilter(QObject*, QEvent* e) override {
            count += e->type() == QEvent::Paint ? 1 : 0;
            return false;
        }
    } counter(paints);
    QApplication::processEvents();
    scope.installEventFilter(&counter);

    // The widget must repaint by itself: nothing else triggers it when frozen.
    QElapsedTimer clock;
    clock.start();
    while (paints == 0 && clock.elapsed() < 3000) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    EXPECT_GT(paints, 0);
    scope.removeEventFilter(&counter);

    EXPECT_TRUE(pictureChanges(scope, 3000));
    engine.acknowledgeAllAlerts();
    EXPECT_FALSE(pictureChanges(scope, 1200));  // steady once acknowledged
}

int main(int argc, char** argv) {
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    ::testing::InitGoogleTest(&argc, argv);
    QApplication app(argc, argv);
    return RUN_ALL_TESTS();
}
