#include <QApplication>
#include <QCommandLineParser>
#include <QPalette>
#include <QStyleFactory>
#include <QTimer>

#include <cstdio>

#include "app/MainWindow.h"
#include "app/PpiWidget.h"
#include "app/RadarEngine.h"
#include "core/Units.h"

namespace {

void applyDarkPalette(QApplication& app) {
    app.setStyle(QStyleFactory::create("Fusion"));
    QPalette p;
    p.setColor(QPalette::Window, QColor(24, 28, 30));
    p.setColor(QPalette::WindowText, QColor(210, 220, 215));
    p.setColor(QPalette::Base, QColor(14, 18, 20));
    p.setColor(QPalette::AlternateBase, QColor(22, 28, 30));
    p.setColor(QPalette::Text, QColor(210, 220, 215));
    p.setColor(QPalette::Button, QColor(36, 42, 46));
    p.setColor(QPalette::ButtonText, QColor(210, 220, 215));
    p.setColor(QPalette::Highlight, QColor(40, 110, 80));
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::ToolTipBase, QColor(36, 42, 46));
    p.setColor(QPalette::ToolTipText, QColor(210, 220, 215));
    app.setPalette(p);
}

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName("RadarGui");
    QApplication::setApplicationName("radar_gui");
    QApplication::setApplicationVersion("0.1.0");
    applyDarkPalette(app);

    QCommandLineParser parser;
    parser.setApplicationDescription("Air surveillance radar operator display");
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption seedOpt("seed", "Simulator random seed (default 2026).", "n", "2026");
    QCommandLineOption shotOpt("screenshot",
                               "Render the window to <file> after --warmup seconds and exit.",
                               "file");
    QCommandLineOption warmOpt("warmup", "Simulated seconds to run before the screenshot.", "s",
                               "90");
    QCommandLineOption selectOpt("select", "Track number to select (screenshot mode).", "tn");
    QCommandLineOption rangeOpt("range", "Initial display range in NM.", "nm");
    QCommandLineOption truthOpt("truth", "Show simulator ground truth.");
    QCommandLineOption ackOpt("acknowledge", "Acknowledge all alerts (screenshot mode).");
    parser.addOptions({seedOpt, shotOpt, warmOpt, selectOpt, rangeOpt, truthOpt, ackOpt});
    parser.process(app);

    MainWindow window(parser.value(seedOpt).toUInt());
    if (parser.isSet(rangeOpt)) {
        window.scope().setDisplayRange(radar::units::nmToMetres(parser.value(rangeOpt).toDouble()));
    }
    if (parser.isSet(truthOpt)) {
        window.scope().setLayerVisible(PpiWidget::Layer::GroundTruth, true);
    }

    if (parser.isSet(shotOpt)) {
        // Headless, deterministic rendering for documentation and CI smoke
        // tests: freeze real-time updates, fast-forward the simulation, grab.
        window.engine().detachFromWallClock();
        window.resize(1600, 960);
        window.show();
        window.engine().fastForward(parser.value(warmOpt).toDouble());
        if (parser.isSet(ackOpt)) {
            window.engine().acknowledgeAllAlerts();
        }
        if (parser.isSet(selectOpt)) {
            window.scope().setSelectedTrack(parser.value(selectOpt).toInt());
        }
        const QString file = parser.value(shotOpt);
        QTimer::singleShot(400, &app, [&window, file] {
            const bool ok = window.grab().save(file);
            std::fprintf(ok ? stdout : stderr, "%s %s\n", ok ? "saved" : "FAILED to save",
                         qPrintable(file));
            QApplication::exit(ok ? 0 : 1);
        });
        return QApplication::exec();
    }

    window.show();
    return QApplication::exec();
}
