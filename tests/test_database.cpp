#include "DatabaseManager.h"
#include <QByteArray>
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QSqlDatabase>
#include <QSqlQuery>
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

    const auto lifetimeModel = QStringLiteral("shared-model");
    const auto dn25 = QStringLiteral("DN25");
    const auto dn50 = QStringLiteral("DN50");
    QVariant openCount;
    check(database.queryLifetimeCount(dn25, lifetimeModel, openCount) && !openCount.isValid());
    check(database.saveLifetimeCount(dn25, lifetimeModel, 4294967295u));
    check(database.saveLifetimeCount(dn50, lifetimeModel, 42));
    check(database.queryLifetimeCount(dn25, lifetimeModel, openCount) && openCount.toUInt() == 4294967295u);
    check(database.saveLifetimeCount(dn25, lifetimeModel, 0));
    check(database.queryLifetimeCount(dn25, lifetimeModel, openCount) && openCount.isValid() && openCount.toUInt() == 0);
    check(database.queryLifetimeCount(dn50, lifetimeModel, openCount) && openCount.toUInt() == 42);
    check(database.queryLifetimeCount(dn25, QStringLiteral("other-model"), openCount) && !openCount.isValid());
    quint32 lifetimeJob = 0;
    quint32 restartedJob = 0;
    check(database.createLifetimeJob(dn50, lifetimeModel, lifetimeJob) && lifetimeJob != 0);
    check(database.queryLifetimeCount(dn50, lifetimeModel, openCount) && openCount.toUInt() == 42);
    check(!database.recordLifetimeJobCount(dn25, lifetimeJob, 99));
    check(database.recordLifetimeJobCount(dn50, lifetimeJob, 50));
    check(database.recordLifetimeJobCount(dn50, lifetimeJob, 45));
    check(database.createLifetimeJob(dn50, lifetimeModel, restartedJob) && restartedJob > lifetimeJob);
    check(database.queryLifetimeCount(dn50, lifetimeModel, openCount) && openCount.toUInt() == 50);
    check(database.recordLifetimeJobCount(dn50, restartedJob, 0));
    check(database.recordLifetimeJobCount(dn50, lifetimeJob, 55));
    check(database.queryLifetimeCount(dn50, lifetimeModel, openCount) && openCount.isValid() && openCount.toUInt() == 0);

    WaterTest::TestRecipeRecord recipe{QStringLiteral("DN25"), QStringLiteral("1"), 8.0, 3.0, 5.0, 0.2};
    check(database.saveTestRecipe(recipe));
    WaterTest::TestRecipeRecord loadedRecipe;
    check(database.queryTestRecipe(QStringLiteral("DN25"), loadedRecipe));
    check(loadedRecipe.model == recipe.model && loadedRecipe.recipeVersion == recipe.recipeVersion &&
          loadedRecipe.highPressure == recipe.highPressure && loadedRecipe.lowPressure == recipe.lowPressure &&
          loadedRecipe.holdPressure == recipe.holdPressure && loadedRecipe.leakLimit == recipe.leakLimit);
    recipe.recipeVersion = QStringLiteral("2");
    recipe.highPressure = 9.0;
    check(database.saveTestRecipe(recipe));
    check(database.queryTestRecipes().size() == 1);
    check(database.queryTestRecipe(QStringLiteral("DN25"), loadedRecipe) &&
          loadedRecipe.recipeVersion == QStringLiteral("2") && loadedRecipe.highPressure == 9.0);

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
    run.productModel = QStringLiteral("shared-model");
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

    QByteArray snapshot(512, 0);
    check(database.saveOverviewSnapshot(snapshot, run.startedAtMs, 2, 1, 4, 30, 0));
    check(database.saveOverviewSnapshot(snapshot, run.startedAtMs, 2, 1, 4, 30, 0));
    check(!database.saveOverviewSnapshot(QByteArray(511, 0), run.startedAtMs, 4, 1, 4, 30, 0));
    const auto trend = database.queryOverviewSnapshots(1, run.startedAtMs, run.startedAtMs);
    check(trend.size() == 1 && trend[0].snapshot.size() == 512 &&
          trend[0].runId == 1 && trend[0].autoState == 4 && trend[0].autoSubStep == 30);
    check(database.queryOverviewSnapshots(2, run.startedAtMs, run.startedAtMs).empty());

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
          loadedRun.status == QStringLiteral("ABORT") && loadedRun.productModel == run.productModel);
    check(database.queryTestRuns(50, QStringLiteral("DN25"), QStringLiteral("shared-model")).size() == 1);
    check(database.queryTestRuns(50, QStringLiteral("DN50"), QStringLiteral("shared-model")).size() == 1);
    check(database.queryTestRuns(50, QStringLiteral("DN100"), QStringLiteral("shared-model")).empty());
    check(database.queryTestRuns().size() == 2);
    check(database.queryTestRuns(50, QStringLiteral("DN25")).size() == 1);
    check(database.queryTestRunProductModels().size() == 1);
    check(database.queryTestRunProductModels(QStringLiteral("DN50")).size() == 1);
    check(loadedStages.size() == 1 && loadedStages[0].stageKey == stage.stageKey &&
          loadedStages[0].measurementDataJson == stage.measurementDataJson);

    const auto stats = database.getStatistics();
    check(stats.testRunRecords == 2 && stats.testStageRecords == 1 && stats.overviewSnapshotRecords == 1);
    database.close();
    {
        QSqlDatabase legacy = QSqlDatabase::database();
        check(legacy.open());
        QSqlQuery query(legacy);
        check(query.exec(QStringLiteral("ALTER TABLE test_runs DROP COLUMN product_model")));
        legacy.close();
    }
    check(database.initialize((temporaryDirectory.path() + "/test.db").toStdString()));
    check(database.queryTestRun(run.id, loadedRun) && loadedRun.productModel.isEmpty());
    database.close();

    std::cout << (failures == 0 ? "PASS: " : "FAIL: ") << checks
              << " database test-run assertions, failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}