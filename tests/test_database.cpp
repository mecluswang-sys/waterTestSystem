#include "DatabaseManager.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <iostream>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir temporaryDirectory;
    if (!temporaryDirectory.isValid())
        return 1;

    WaterTest::DatabaseManager database;
    if (!database.initialize((temporaryDirectory.path() + "/test.db").toStdString()))
    {
        std::cerr << database.getLastError() << '\n';
        return 1;
    }

    int checks = 0;
    int failures = 0;
    auto check = [&](bool condition)
    {
        ++checks;
        if (!condition)
            ++failures;
    };

    WaterTest::TestRunRecord invalidRun;
    invalidRun.id = QStringLiteral("invalid-run");
    invalidRun.model = QStringLiteral("DN25");
    invalidRun.fixtureId = QStringLiteral("CLAMP_DN50");
    invalidRun.startedAtMs = 1700000000000;
    check(!database.createTestRun(invalidRun));

    WaterTest::TestRunRecord run;
    run.id = QStringLiteral("run-1");
    run.model = QStringLiteral("DN25");
    run.fixtureId = QStringLiteral("CLAMP_DN25");
    run.serialNumber = QStringLiteral("TEST-0001");
    run.recipeId = QStringLiteral("draft-recipe");
    run.recipeVersion = QStringLiteral("draft-1");
    run.startedAtMs = 1700000000000;
    check(database.createTestRun(run));

    WaterTest::TestRunRecord concurrentRun = run;
    concurrentRun.id = QStringLiteral("run-2");
    concurrentRun.model = QStringLiteral("DN50");
    concurrentRun.fixtureId = QStringLiteral("CLAMP_DN50");
    check(!database.createTestRun(concurrentRun));

    WaterTest::TestStageRecord stage;
    stage.runId = run.id;
    stage.stageKey = QStringLiteral("high_pressure_open");
    stage.status = QStringLiteral("PASS");
    stage.startedAtMs = run.startedAtMs;
    stage.endedAtMs = run.startedAtMs + 1200;
    stage.measurementDataJson = QStringLiteral("{\"pressure_kpa\":125.0}");
    stage.resultDataJson = QStringLiteral("{\"opened\":true}");
    stage.message = QStringLiteral("offline persistence fixture");
    check(database.saveTestStage(stage));
    check(!database.saveTestStage(
        WaterTest::TestStageRecord{run.id, QStringLiteral("unknown_stage"), QStringLiteral("PASS")}));

    check(database.finishTestRun(run.id, QStringLiteral("ABORT"), run.startedAtMs + 1500,
                                 QStringLiteral("offline persistence fixture")));
    check(!database.saveTestStage(stage));

    WaterTest::TestRunRecord nextRun = concurrentRun;
    nextRun.id = QStringLiteral("run-3");
    check(database.createTestRun(nextRun));

    WaterTest::TestRunRecord loadedRun;
    check(database.queryTestRun(run.id, loadedRun));
    const auto loadedStages = database.queryTestStages(run.id);
    check(loadedRun.model == run.model && loadedRun.fixtureId == run.fixtureId &&
          loadedRun.status == QStringLiteral("ABORT"));
    check(loadedStages.size() == 1 && loadedStages[0].stageKey == stage.stageKey &&
          loadedStages[0].measurementDataJson == stage.measurementDataJson);

    const auto stats = database.getStatistics();
    check(stats.testRunRecords == 2 && stats.testStageRecords == 1);
    database.close();

    std::cout << (failures == 0 ? "PASS: " : "FAIL: ") << checks
              << " database test-run assertions, failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}