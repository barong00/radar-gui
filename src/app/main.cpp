#include <QApplication>
#include <QCommandLineParser>
#include <QMessageBox>
#include <QPalette>
#include <QSettings>
#include <QStyleFactory>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>

#include "app/MainWindow.h"
#include "app/Options.h"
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

// Windows GUI programs have no console, so an interactive start also gets a
// dialog. Headless runs must never block on one.
int rejectOption(const QString& message, bool headless) {
    std::fprintf(stderr, "%s\n", qPrintable(message));
    if (!headless) {
        QMessageBox::critical(nullptr, "Radar GUI", message);
    }
    return 2;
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
    QCommandLineOption rangeOpt("range", "Initial display range in NM: 5, 10, 20, 40 or 80.", "nm");
    QCommandLineOption truthOpt("truth", "Show simulator ground truth.");
    QCommandLineOption ackOpt("acknowledge", "Acknowledge all alerts (screenshot mode).");
    QCommandLineOption replayOpt("replay", "Replay a recording instead of the live simulation.",
                                 "file");
    QCommandLineOption faultOpt("fault",
                                "Simulate a failed unit: antenna, transmitter, receiver or "
                                "processor (in screenshot mode: after --warmup).",
                                "unit");
    QCommandLineOption modelOpt("model",
                                "Target classifier model (default: the one built in). If it "
                                "cannot be loaded the radar runs without classification.",
                                "file");
    QCommandLineOption recordOpt("record", "Save the recording after --warmup (screenshot mode).",
                                 "file");
    parser.addOptions({seedOpt, shotOpt, warmOpt, selectOpt, rangeOpt, truthOpt, ackOpt, replayOpt,
                       faultOpt, recordOpt, modelOpt});
    parser.process(app);

    const bool headless = parser.isSet(shotOpt);
    QTemporaryDir settingsDir;
    if (headless) {
        // Rendering must not depend on, or change, the user's saved window layout.
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    }
    const auto seed = options::parseSeed(parser.value(seedOpt));
    if (!seed) {
        return rejectOption("--seed must be a whole number from 0 to 4294967295.", headless);
    }
    const auto warmup = options::parseWarmup(parser.value(warmOpt));
    if (!warmup) {
        return rejectOption("--warmup must be a number of seconds, 0 or more.", headless);
    }
    const auto rangeNm = options::parseRangeNm(parser.value(rangeOpt));
    if (parser.isSet(rangeOpt) && !rangeNm) {
        return rejectOption("--range must be 5, 10, 20, 40 or 80 (NM).", headless);
    }
    const auto fault = options::parseSubsystem(parser.value(faultOpt));
    if (parser.isSet(faultOpt) && !fault) {
        return rejectOption("--fault must be antenna, transmitter, receiver or processor.",
                            headless);
    }

    MainWindow window(*seed, parser.isSet(modelOpt) ? parser.value(modelOpt)
                                                    : MainWindow::defaultModelPath());
    if (rangeNm) {
        window.scope().setDisplayRange(radar::units::nmToMetres(*rangeNm));
    }
    if (parser.isSet(truthOpt)) {
        window.scope().setLayerVisible(PpiWidget::Layer::GroundTruth, true);
    }
    if (parser.isSet(replayOpt)) {
        const QString error = window.openRecording(parser.value(replayOpt));
        if (!error.isEmpty()) {
            return rejectOption(error, headless);
        }
    }
    const auto injectFault = [&] {
        if (fault) {
            window.engine().simulateFault(*fault, radar::Health::Failed);
        }
    };

    if (headless) {
        // Headless, deterministic rendering for documentation and CI smoke
        // tests: freeze real-time updates, fast-forward the simulation, grab.
        window.engine().detachFromWallClock();
        window.resize(1600, 960);
        window.show();
        window.engine().fastForward(*warmup);
        if (parser.isSet(recordOpt)) {
            const QString error = window.saveRecording(parser.value(recordOpt));
            if (!error.isEmpty()) {
                return rejectOption(error, headless);
            }
        }
        injectFault();
        if (parser.isSet(ackOpt)) {
            window.engine().acknowledgeAllAlerts();
        }
        if (parser.isSet(selectOpt)) {
            window.scope().setSelectedTrack(parser.value(selectOpt).toInt());
        }
        window.engine().waitForClassifier();  // the picture must not depend on thread timing
        const QString file = parser.value(shotOpt);
        QTimer::singleShot(400, &app, [&window, file] {
            const bool ok = window.grab().save(file);
            std::fprintf(ok ? stdout : stderr, "%s %s\n", ok ? "saved" : "FAILED to save",
                         qPrintable(file));
            QApplication::exit(ok ? 0 : 1);
        });
        return QApplication::exec();
    }

    injectFault();
    window.show();
    return QApplication::exec();
}
