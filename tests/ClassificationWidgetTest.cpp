#include <gtest/gtest.h>

#include <QFile>
#include <QLabel>
#include <QTableView>
#include <QTemporaryDir>

#include "app/LogModel.h"
#include "app/MainWindow.h"
#include "app/PpiWidget.h"
#include "app/RadarEngine.h"
#include "app/RadarPanel.h"
#include "app/TrackTableModel.h"

namespace {

void run(MainWindow& window, double seconds) {
    window.engine().detachFromWallClock();
    window.engine().fastForward(seconds);
    window.engine().waitForClassifier();
}

QAbstractItemModel* trackList(MainWindow& window) {
    for (QTableView* view : window.findChildren<QTableView*>()) {
        if (view->model()->columnCount() == TrackTableModel::ColumnCount &&
            view->model()->headerData(TrackTableModel::Class, Qt::Horizontal).toString() == "Class") {
            return view->model();
        }
    }
    return nullptr;
}

// Refreshes the list and returns the Class text of each track by number.
std::map<int, QString> classColumn(MainWindow& window) {
    window.findChild<TrackTableModel*>()->refreshNow();
    QAbstractItemModel* list = trackList(window);
    std::map<int, QString> out;
    for (int r = 0; list != nullptr && r < list->rowCount(); ++r) {
        out[list->index(r, 0).data(TrackTableModel::TrackNumberRole).toInt()] =
            list->index(r, TrackTableModel::Class).data().toString();
    }
    return out;
}

QString detailsText(MainWindow& window) {
    for (QLabel* label : window.findChildren<QLabel*>()) {
        if (label->text().contains("Identity")) {
            return label->text();
        }
    }
    return {};
}

// A valid model that is never sure: every class about equally likely.
QString unsureModel(const QTemporaryDir& dir) {
    QByteArray text = "radar-forest,1\nfeatures";
    for (const char* name : radar::kFeatureNames) {
        text += QByteArray(",") + name;
    }
    text += "\nclasses,Aircraft,Helicopter,UAV\nunknown_threshold,0.6\n"
            "tree,1\nL,0.4,0.35,0.25\nend\n";
    const QString path = dir.filePath("model.forest");
    QFile out(path);
    EXPECT_TRUE(out.open(QIODevice::WriteOnly));
    out.write(text);
    return path;
}

}  // namespace

TEST(Classification, ResultsReachTheListTheDetailsTheScopeAndTheLog) {
    MainWindow window(2026u);
    RadarEngine& engine = window.engine();
    ASSERT_TRUE(engine.classifierAvailable()) << engine.classifierStatus().toStdString();
    run(window, 180.0);

    const auto column = classColumn(window);
    ASSERT_FALSE(column.empty());
    int classified = 0;
    for (const auto& [tn, text] : column) {
        const auto c = engine.classification(tn);
        if (!c) {
            EXPECT_EQ(text, QString::fromUtf8("…"));
            continue;
        }
        ++classified;
        if (c->targetClass == radar::TargetClass::Unknown) {
            EXPECT_EQ(text, "Unknown");
        } else {
            // The list shows the same class and the confidence as a whole percentage.
            EXPECT_EQ(text, QString("%1 %2 %").arg(radar::toString(c->targetClass))
                                .arg(std::lround(c->confidence * 100.0)));
        }
    }
    EXPECT_GE(classified, 8);

    // Details of a classified track.
    int tn = 0;
    for (const auto& [n, text] : column) {
        const auto c = engine.classification(n);
        if (c && c->targetClass != radar::TargetClass::Unknown) {
            tn = n;
        }
    }
    ASSERT_NE(tn, 0);
    window.scope().setSelectedTrack(tn);
    const auto c = *engine.classification(tn);
    const QString details = detailsText(window);
    EXPECT_TRUE(details.contains(radar::toString(c.targetClass)));
    EXPECT_TRUE(details.contains(QString("confidence %1 %").arg(std::lround(c.confidence * 100.0))))
        << details.toStdString();
    EXPECT_TRUE(details.contains("RCS"));

    // A class change is logged.
    bool logged = false;
    for (const auto& e : engine.log().events()) {
        logged |= e.type == radar::EventType::Classified && e.trackNumber == tn;
    }
    EXPECT_TRUE(logged);
    EXPECT_FALSE(window.findChild<RadarPanel*>()
                     ->findChild<QLabel*>(QString(), Qt::FindChildrenRecursively) == nullptr);
}

TEST(Classification, UnsureModelShowsUnknownClearly) {
    QTemporaryDir dir;
    MainWindow window(2026u, unsureModel(dir));
    RadarEngine& engine = window.engine();
    ASSERT_TRUE(engine.classifierAvailable()) << engine.classifierStatus().toStdString();
    run(window, 180.0);

    int unknown = 0;
    for (const auto& [tn, text] : classColumn(window)) {
        const auto c = engine.classification(tn);
        if (c && c->targetClass == radar::TargetClass::Unknown) {
            EXPECT_EQ(text, "Unknown");
            ++unknown;
            window.scope().setSelectedTrack(tn);
        }
    }
    EXPECT_GE(unknown, 8);
    EXPECT_TRUE(detailsText(window).contains("best guess")) << detailsText(window).toStdString();
}

TEST(Classification, MissingModelLeavesTheRadarWorking) {
    MainWindow window(2026u, "does/not/exist.forest");
    RadarEngine& engine = window.engine();
    EXPECT_FALSE(engine.classifierAvailable());
    EXPECT_TRUE(engine.classifierStatus().startsWith("off:"));
    run(window, 120.0);

    const auto column = classColumn(window);
    EXPECT_GE(column.size(), 8u);  // tracking is unaffected
    for (const auto& [tn, text] : column) {
        EXPECT_EQ(text, "n/a");
        EXPECT_FALSE(engine.classification(tn));
    }
    EXPECT_GT(engine.alerts().alerts().size(), 0u);
}

TEST(Classification, DamagedModelIsRefused) {
    QTemporaryDir dir;
    const QString path = dir.filePath("bad.forest");
    QFile out(path);
    ASSERT_TRUE(out.open(QIODevice::WriteOnly));
    out.write("radar-forest,1\nfeatures,speed_mps\nclasses,Aircraft,Helicopter,UAV\n");
    out.close();
    MainWindow window(2026u, path);
    EXPECT_FALSE(window.engine().classifierAvailable());
    run(window, 30.0);
}

TEST(Classification, ReplayIsClassifiedAgain) {
    MainWindow window(2026u);
    RadarEngine& engine = window.engine();
    run(window, 150.0);
    QTemporaryDir dir;
    const QString path = dir.filePath("s.radarrec");
    ASSERT_EQ(window.saveRecording(path), QString());
    ASSERT_EQ(window.openRecording(path), QString());
    run(window, 150.0);
    int classified = 0;
    for (const auto& t : engine.tracker().tracks()) {
        classified += t.isDisplayed() && engine.classification(t.trackNumber) ? 1 : 0;
    }
    EXPECT_GE(classified, 8);
}
