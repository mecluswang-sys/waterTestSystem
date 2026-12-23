#include "DatabaseManager.h"
#include "TestRunStore.h"
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include <QDateTime>
#include <cmath>

namespace WaterTest
{
    namespace
    {
        bool isTestModel(const QString &model)
        {
            return model == QStringLiteral("DN25") || model == QStringLiteral("DN50") ||
                   model == QStringLiteral("DN100");
        }

        bool isTestRunFinalStatus(const QString &status)
        {
            return status == QStringLiteral("PASS") || status == QStringLiteral("FAIL") ||
                   status == QStringLiteral("ABORT") || status == QStringLiteral("FAULT");
        }

        bool isTestStageKey(const QString &stageKey)
        {
            static const QStringList stageKeys = {
                QStringLiteral("high_pressure_open"), QStringLiteral("high_pressure_leak"),
                QStringLiteral("low_pressure_open"), QStringLiteral("low_pressure_leak"),
                QStringLiteral("hold_pressure"), QStringLiteral("cv_calculation")};
            return stageKeys.contains(stageKey);
        }

        bool isTestStageStatus(const QString &status)
        {
            static const QStringList statuses = {
                QStringLiteral("PENDING"), QStringLiteral("RUNNING"), QStringLiteral("PASS"),
                QStringLiteral("FAIL"), QStringLiteral("SKIPPED"), QStringLiteral("ABORT"),
                QStringLiteral("FAULT")};
            return statuses.contains(status);
        }

        bool isJsonObject(const QString &text)
        {
            QJsonParseError error;
            const auto document = QJsonDocument::fromJson(text.toUtf8(), &error);
            return error.error == QJsonParseError::NoError && document.isObject();
        }
    }

    namespace Internal
    {
        bool createTestRunTables(QSqlDatabase &database, std::string &lastError)
        {
            const QStringList statements = {
                QStringLiteral("PRAGMA foreign_keys = ON"),
                QStringLiteral(R"(
                    CREATE TABLE IF NOT EXISTS test_recipes (
                        model TEXT PRIMARY KEY NOT NULL CHECK(model IN ('DN25', 'DN50', 'DN100')),
                        recipe_version TEXT NOT NULL,
                        high_pressure REAL NOT NULL,
                        low_pressure REAL NOT NULL,
                        hold_pressure REAL NOT NULL,
                        leak_limit REAL NOT NULL,
                        updated_at_ms INTEGER NOT NULL
                    )
                )"),
                QStringLiteral(R"(
                    CREATE TABLE IF NOT EXISTS test_runs (
                        id TEXT PRIMARY KEY NOT NULL,
                        model TEXT NOT NULL CHECK(model IN ('DN25', 'DN50', 'DN100')),
                        fixture_id TEXT NOT NULL CHECK(fixture_id IN ('CLAMP_DN25', 'CLAMP_DN50', 'CLAMP_DN100')),
                        serial_number TEXT NOT NULL DEFAULT '',
                        batch_number TEXT NOT NULL DEFAULT '',
                        operator_id TEXT NOT NULL DEFAULT '',
                        recipe_id TEXT NOT NULL DEFAULT '',
                        product_model TEXT NOT NULL DEFAULT '',
                        recipe_version TEXT NOT NULL DEFAULT '',
                        status TEXT NOT NULL CHECK(status IN ('RUNNING', 'PASS', 'FAIL', 'ABORT', 'FAULT')),
                        started_at_ms INTEGER NOT NULL,
                        ended_at_ms INTEGER,
                        summary TEXT NOT NULL DEFAULT '',
                        cv_value REAL,
                        cv_unit TEXT NOT NULL DEFAULT '',
                        cv_algorithm_version TEXT NOT NULL DEFAULT '',
                        CHECK(ended_at_ms IS NULL OR ended_at_ms >= started_at_ms),
                        CHECK((model = 'DN25' AND fixture_id = 'CLAMP_DN25') OR
                              (model = 'DN50' AND fixture_id = 'CLAMP_DN50') OR
                              (model = 'DN100' AND fixture_id = 'CLAMP_DN100')),
                        CHECK(status = 'RUNNING' OR ended_at_ms IS NOT NULL)
                    )
                )"),
                QStringLiteral(R"(
                    CREATE TABLE IF NOT EXISTS test_stage_results (
                        run_id TEXT NOT NULL,
                        stage_key TEXT NOT NULL CHECK(stage_key IN (
                            'high_pressure_open', 'high_pressure_leak', 'low_pressure_open',
                            'low_pressure_leak', 'hold_pressure', 'cv_calculation')),
                        status TEXT NOT NULL CHECK(status IN (
                            'PENDING', 'RUNNING', 'PASS', 'FAIL', 'SKIPPED', 'ABORT', 'FAULT')),
                        started_at_ms INTEGER,
                        ended_at_ms INTEGER,
                        measurement_data_json TEXT NOT NULL DEFAULT '{}',
                        result_data_json TEXT NOT NULL DEFAULT '{}',
                        failure_code TEXT NOT NULL DEFAULT '',
                        message TEXT NOT NULL DEFAULT '',
                        PRIMARY KEY(run_id, stage_key),
                        FOREIGN KEY(run_id) REFERENCES test_runs(id) ON DELETE CASCADE,
                        CHECK(ended_at_ms IS NULL OR
                              (started_at_ms IS NOT NULL AND ended_at_ms >= started_at_ms))
                    )
                )"),
                QStringLiteral(R"(
                    CREATE TABLE IF NOT EXISTS lifetime_counts (
                        line TEXT NOT NULL,
                        product_model TEXT NOT NULL,
                        open_count INTEGER NOT NULL,
                        PRIMARY KEY(line, product_model)
                    )
                )"),
                QStringLiteral(R"(
                    CREATE TABLE IF NOT EXISTS lifetime_jobs (
                        id INTEGER PRIMARY KEY AUTOINCREMENT CHECK(id BETWEEN 1 AND 4294967295),
                        line TEXT NOT NULL,
                        product_model TEXT NOT NULL,
                        open_count INTEGER
                    )
                )"),
                QStringLiteral("CREATE INDEX IF NOT EXISTS idx_lifetime_jobs_model "
                               "ON lifetime_jobs(line, product_model, id DESC) WHERE open_count IS NOT NULL"),
                QStringLiteral("CREATE INDEX IF NOT EXISTS idx_test_runs_started ON test_runs(started_at_ms DESC)"),
                QStringLiteral("CREATE UNIQUE INDEX IF NOT EXISTS idx_test_runs_one_active "
                               "ON test_runs(status) WHERE status = 'RUNNING'"),
                QStringLiteral("CREATE INDEX IF NOT EXISTS idx_test_stage_run "
                               "ON test_stage_results(run_id, stage_key)")};

            for (const QString &statement : statements)
            {
                QSqlQuery query(database);
                if (!query.exec(statement))
                {
                    lastError = "创建测试记录表失败: " + query.lastError().text().toStdString();
                    return false;
                }
            }
            QSqlQuery columns(database);
            if (!columns.exec(QStringLiteral("PRAGMA table_info(test_runs)")))
            {
                lastError = "检查测试记录结构失败: " + columns.lastError().text().toStdString();
                return false;
            }
            bool hasProductModel = false;
            while (columns.next())
                hasProductModel = hasProductModel || columns.value(1).toString() == QStringLiteral("product_model");
            if (!hasProductModel)
            {
                QSqlQuery migration(database);
                if (!migration.exec(QStringLiteral("ALTER TABLE test_runs ADD COLUMN product_model TEXT NOT NULL DEFAULT ''")))
                {
                    lastError = "升级测试记录结构失败: " + migration.lastError().text().toStdString();
                    return false;
                }
            }
            return true;
        }
    }

    bool DatabaseManager::saveLifetimeCount(const QString &line, const QString &productModel, quint32 openCount)
    {
        QSqlQuery query(m_database);
        query.prepare(R"(
            INSERT INTO lifetime_counts (line, product_model, open_count) VALUES (?, ?, ?)
            ON CONFLICT(line, product_model) DO UPDATE SET open_count = excluded.open_count
        )");
        query.addBindValue(line);
        query.addBindValue(productModel);
        query.addBindValue(QVariant::fromValue(static_cast<qint64>(openCount)));
        if (query.exec())
            return true;
        m_lastError = "保存寿命累计失败: " + query.lastError().text().toStdString();
        return false;
    }

    bool DatabaseManager::queryLifetimeCount(const QString &line, const QString &productModel, QVariant &openCount)
    {
        openCount = QVariant();
        QSqlQuery query(m_database);
        query.prepare(R"(
            SELECT COALESCE(
                (SELECT open_count FROM lifetime_jobs WHERE line = :line AND product_model = :model
                 AND open_count IS NOT NULL ORDER BY id DESC LIMIT 1),
                (SELECT open_count FROM lifetime_counts WHERE line = :line AND product_model = :model)
            )
        )");
        query.bindValue(QStringLiteral(":line"), line);
        query.bindValue(QStringLiteral(":model"), productModel);
        if (query.exec())
        {
            if (query.next() && !query.isNull(0))
                openCount = query.value(0);
            if (!query.lastError().isValid())
                return true;
        }
        m_lastError = "读取寿命累计失败: " + query.lastError().text().toStdString();
        return false;
    }

    bool DatabaseManager::createLifetimeJob(const QString &line, const QString &productModel, quint32 &jobId)
    {
        jobId = 0;
        QSqlQuery query(m_database);
        query.prepare(QStringLiteral("INSERT INTO lifetime_jobs (line, product_model) VALUES (?, ?)"));
        query.addBindValue(line);
        query.addBindValue(productModel);
        if (query.exec())
        {
            jobId = query.lastInsertId().toUInt();
            return jobId != 0;
        }
        m_lastError = "创建寿命作业失败: " + query.lastError().text().toStdString();
        return false;
    }

    bool DatabaseManager::recordLifetimeJobCount(const QString &line, quint32 jobId, quint32 openCount)
    {
        QSqlQuery query(m_database);
        query.prepare(R"(
            UPDATE lifetime_jobs
            SET open_count = MAX(COALESCE(open_count, :count), :count)
            WHERE id = :job AND line = :line
        )");
        query.bindValue(QStringLiteral(":count"), static_cast<qint64>(openCount));
        query.bindValue(QStringLiteral(":job"), static_cast<qint64>(jobId));
        query.bindValue(QStringLiteral(":line"), line);
        if (!query.exec())
        {
            m_lastError = "保存寿命作业累计失败: " + query.lastError().text().toStdString();
            return false;
        }
        if (query.numRowsAffected() == 1)
            return true;
        m_lastError = "回传的寿命作业号不属于该产线";
        return false;
    }

    bool DatabaseManager::saveTestRecipe(const TestRecipeRecord &recipe)
    {
        if (!isTestModel(recipe.model) || recipe.recipeVersion.trimmed().isEmpty() ||
            !std::isfinite(recipe.highPressure) || !std::isfinite(recipe.lowPressure) ||
            !std::isfinite(recipe.holdPressure) || !std::isfinite(recipe.leakLimit))
        {
            m_lastError = "保存配方失败：型号、版本或数值无效";
            return false;
        }

        QSqlQuery query(m_database);
        query.prepare(R"(
            INSERT INTO test_recipes
            (model, recipe_version, high_pressure, low_pressure, hold_pressure, leak_limit, updated_at_ms)
            VALUES (?, ?, ?, ?, ?, ?, ?)
            ON CONFLICT(model) DO UPDATE SET
                recipe_version = excluded.recipe_version,
                high_pressure = excluded.high_pressure,
                low_pressure = excluded.low_pressure,
                hold_pressure = excluded.hold_pressure,
                leak_limit = excluded.leak_limit,
                updated_at_ms = excluded.updated_at_ms
        )");
        query.addBindValue(recipe.model);
        query.addBindValue(recipe.recipeVersion);
        query.addBindValue(recipe.highPressure);
        query.addBindValue(recipe.lowPressure);
        query.addBindValue(recipe.holdPressure);
        query.addBindValue(recipe.leakLimit);
        query.addBindValue(QDateTime::currentMSecsSinceEpoch());
        if (!query.exec())
        {
            m_lastError = "保存配方失败: " + query.lastError().text().toStdString();
            return false;
        }
        return true;
    }

    std::vector<TestRecipeRecord> DatabaseManager::queryTestRecipes()
    {
        std::vector<TestRecipeRecord> recipes;
        QSqlQuery query(m_database);
        if (!query.exec("SELECT model, recipe_version, high_pressure, low_pressure, hold_pressure, leak_limit FROM test_recipes ORDER BY model"))
        {
            m_lastError = "查询配方失败: " + query.lastError().text().toStdString();
            return recipes;
        }
        while (query.next())
        {
            recipes.push_back({query.value(0).toString(), query.value(1).toString(),
                               query.value(2).toDouble(), query.value(3).toDouble(),
                               query.value(4).toDouble(), query.value(5).toDouble()});
        }
        return recipes;
    }

    bool DatabaseManager::queryTestRecipe(const QString &model, TestRecipeRecord &recipe)
    {
        QSqlQuery query(m_database);
        query.prepare("SELECT model, recipe_version, high_pressure, low_pressure, hold_pressure, leak_limit FROM test_recipes WHERE model = ?");
        query.addBindValue(model);
        if (!query.exec() || !query.next())
        {
            m_lastError = "未找到型号配方";
            return false;
        }
        recipe = {query.value(0).toString(), query.value(1).toString(),
                  query.value(2).toDouble(), query.value(3).toDouble(),
                  query.value(4).toDouble(), query.value(5).toDouble()};
        return true;
    }

    bool DatabaseManager::createTestRun(const TestRunRecord &record)
    {
        const QString expectedFixture = QStringLiteral("CLAMP_%1").arg(record.model);
        if (record.id.trimmed().isEmpty() || !isTestModel(record.model) ||
            record.fixtureId != expectedFixture || record.status != QStringLiteral("RUNNING") ||
            record.startedAtMs <= 0)
        {
            m_lastError = "测试作业无效：型号、夹装台、初始状态或开始时间不合法";
            return false;
        }

        QSqlQuery query(m_database);
        query.prepare(R"(
            INSERT INTO test_runs
            (id, model, fixture_id, serial_number, batch_number, operator_id,
             recipe_id, recipe_version, status, started_at_ms, product_model)
            VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        )");
        query.addBindValue(record.id);
        query.addBindValue(record.model);
        query.addBindValue(record.fixtureId);
        query.addBindValue(record.serialNumber.isNull() ? QStringLiteral("") : record.serialNumber);
        query.addBindValue(record.batchNumber.isNull() ? QStringLiteral("") : record.batchNumber);
        query.addBindValue(record.operatorId.isNull() ? QStringLiteral("") : record.operatorId);
        query.addBindValue(record.recipeId.isNull() ? QStringLiteral("") : record.recipeId);
        query.addBindValue(record.recipeVersion.isNull() ? QStringLiteral("") : record.recipeVersion);
        query.addBindValue(record.status);
        query.addBindValue(record.startedAtMs);
        query.addBindValue(record.productModel.isNull() ? QStringLiteral("") : record.productModel);
        if (!query.exec())
        {
            m_lastError = "创建测试作业失败: " + query.lastError().text().toStdString();
            return false;
        }
        return true;
    }

    bool DatabaseManager::saveTestStage(const TestStageRecord &record)
    {
        if (record.runId.trimmed().isEmpty() || !isTestStageKey(record.stageKey) ||
            !isTestStageStatus(record.status) ||
            (record.startedAtMs > 0 && record.endedAtMs > 0 && record.endedAtMs < record.startedAtMs) ||
            (record.status == QStringLiteral("RUNNING") && record.startedAtMs <= 0) ||
            !isJsonObject(record.measurementDataJson) || !isJsonObject(record.resultDataJson))
        {
            m_lastError = "测试阶段无效：阶段、状态、时间或 JSON 数据不合法";
            return false;
        }

        if (!m_database.transaction())
        {
            m_lastError = "保存测试阶段失败：无法启动数据库事务";
            return false;
        }

        QSqlQuery activeRun(m_database);
        activeRun.prepare("SELECT 1 FROM test_runs WHERE id = ? AND status = 'RUNNING'");
        activeRun.addBindValue(record.runId);
        if (!activeRun.exec() || !activeRun.next())
        {
            m_lastError = "保存测试阶段失败：作业不存在或已结束";
            m_database.rollback();
            return false;
        }

        QSqlQuery query(m_database);
        query.prepare(R"(
            INSERT INTO test_stage_results
            (run_id, stage_key, status, started_at_ms, ended_at_ms,
             measurement_data_json, result_data_json, failure_code, message)
            VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)
            ON CONFLICT(run_id, stage_key) DO UPDATE SET
                status = excluded.status,
                started_at_ms = excluded.started_at_ms,
                ended_at_ms = excluded.ended_at_ms,
                measurement_data_json = excluded.measurement_data_json,
                result_data_json = excluded.result_data_json,
                failure_code = excluded.failure_code,
                message = excluded.message
        )");
        query.addBindValue(record.runId);
        query.addBindValue(record.stageKey);
        query.addBindValue(record.status);
        query.addBindValue(record.startedAtMs > 0 ? QVariant(record.startedAtMs) : QVariant());
        query.addBindValue(record.endedAtMs > 0 ? QVariant(record.endedAtMs) : QVariant());
        query.addBindValue(record.measurementDataJson);
        query.addBindValue(record.resultDataJson);
        query.addBindValue(record.failureCode.isNull() ? QStringLiteral("") : record.failureCode);
        query.addBindValue(record.message.isNull() ? QStringLiteral("") : record.message);
        if (!query.exec() || !m_database.commit())
        {
            m_lastError = "保存测试阶段失败: " + query.lastError().text().toStdString();
            m_database.rollback();
            return false;
        }
        return true;
    }

    bool DatabaseManager::finishTestRun(const QString &runId, const QString &status,
                                        qint64 endedAtMs, const QString &summary,
                                        bool cvValid, double cvValue,
                                        const QString &cvUnit,
                                        const QString &cvAlgorithmVersion)
    {
        if (runId.trimmed().isEmpty() || !isTestRunFinalStatus(status) || endedAtMs <= 0 ||
            (cvValid && (!std::isfinite(cvValue) || cvUnit.trimmed().isEmpty() ||
                         cvAlgorithmVersion.trimmed().isEmpty())))
        {
            m_lastError = "结束测试作业失败：状态、结束时间或 CV 结果无效";
            return false;
        }

        QSqlQuery query(m_database);
        query.prepare(R"(
            UPDATE test_runs SET status = ?, ended_at_ms = ?, summary = ?,
                cv_value = ?, cv_unit = ?, cv_algorithm_version = ?
            WHERE id = ? AND status = 'RUNNING' AND started_at_ms <= ?
        )");
        query.addBindValue(status);
        query.addBindValue(endedAtMs);
        query.addBindValue(summary.isNull() ? QStringLiteral("") : summary);
        query.addBindValue(cvValid ? QVariant(cvValue) : QVariant());
        query.addBindValue(cvValid && !cvUnit.isNull() ? cvUnit : QStringLiteral(""));
        query.addBindValue(cvValid && !cvAlgorithmVersion.isNull() ? cvAlgorithmVersion : QStringLiteral(""));
        query.addBindValue(runId);
        query.addBindValue(endedAtMs);
        if (!query.exec() || query.numRowsAffected() != 1)
        {
            m_lastError = "结束测试作业失败：作业不存在、已结束或结束时间早于开始时间";
            return false;
        }
        return true;
    }

    bool DatabaseManager::queryTestRun(const QString &runId, TestRunRecord &record)
    {
        QSqlQuery query(m_database);
        query.prepare(R"(
            SELECT id, model, fixture_id, serial_number, batch_number, operator_id,
                   recipe_id, recipe_version, status, started_at_ms, ended_at_ms,
                   summary, cv_value, cv_unit, cv_algorithm_version, product_model
            FROM test_runs WHERE id = ?
        )");
        query.addBindValue(runId);
        if (!query.exec())
        {
            m_lastError = "查询测试作业失败: " + query.lastError().text().toStdString();
            return false;
        }
        if (!query.next())
            return false;

        record.id = query.value(0).toString();
        record.model = query.value(1).toString();
        record.fixtureId = query.value(2).toString();
        record.serialNumber = query.value(3).toString();
        record.batchNumber = query.value(4).toString();
        record.operatorId = query.value(5).toString();
        record.recipeId = query.value(6).toString();
        record.recipeVersion = query.value(7).toString();
        record.status = query.value(8).toString();
        record.startedAtMs = query.value(9).toLongLong();
        record.endedAtMs = query.value(10).toLongLong();
        record.summary = query.value(11).toString();
        record.cvValid = !query.value(12).isNull();
        record.cvValue = query.value(12).toDouble();
        record.cvUnit = query.value(13).toString();
        record.cvAlgorithmVersion = query.value(14).toString();
        record.productModel = query.value(15).toString();
        return true;
    }

    std::vector<TestRunRecord> DatabaseManager::queryTestRuns(int limit, const QString &line, const QString &productModel)
    {
        std::vector<TestRunRecord> result;
        QSqlQuery query(m_database);
        query.prepare("SELECT id FROM test_runs WHERE (? = '' OR model = ?) "
                      "AND (? = '' OR product_model = ?) ORDER BY started_at_ms DESC LIMIT ?");
        const QString lineFilter = line.isNull() ? QStringLiteral("") : line;
        const QString modelFilter = productModel.isNull() ? QStringLiteral("") : productModel;
        query.addBindValue(lineFilter);
        query.addBindValue(lineFilter);
        query.addBindValue(modelFilter);
        query.addBindValue(modelFilter);
        query.addBindValue(limit > 0 ? limit : 50);
        if (!query.exec())
        {
            m_lastError = "查询测试作业列表失败: " + query.lastError().text().toStdString();
            return result;
        }
        while (query.next())
        {
            TestRunRecord record;
            if (queryTestRun(query.value(0).toString(), record))
                result.push_back(std::move(record));
        }
        return result;
    }

    std::vector<QString> DatabaseManager::queryTestRunProductModels(const QString &line)
    {
        std::vector<QString> result;
        QSqlQuery query(m_database);
        query.prepare("SELECT DISTINCT product_model FROM test_runs WHERE product_model <> '' "
                      "AND (? = '' OR model = ?) ORDER BY product_model");
        const QString lineFilter = line.isNull() ? QStringLiteral("") : line;
        query.addBindValue(lineFilter);
        query.addBindValue(lineFilter);
        if (!query.exec())
        {
            m_lastError = "查询测试记录产品型号失败: " + query.lastError().text().toStdString();
            return result;
        }
        while (query.next())
            result.push_back(query.value(0).toString());
        return result;
    }

    std::vector<TestStageRecord> DatabaseManager::queryTestStages(const QString &runId)
    {
        std::vector<TestStageRecord> result;
        QSqlQuery query(m_database);
        query.prepare(R"(
            SELECT run_id, stage_key, status, started_at_ms, ended_at_ms,
                   measurement_data_json, result_data_json, failure_code, message
            FROM test_stage_results WHERE run_id = ? ORDER BY rowid
        )");
        query.addBindValue(runId);
        if (!query.exec())
        {
            m_lastError = "查询测试阶段失败: " + query.lastError().text().toStdString();
            return result;
        }
        while (query.next())
        {
            TestStageRecord record;
            record.runId = query.value(0).toString();
            record.stageKey = query.value(1).toString();
            record.status = query.value(2).toString();
            record.startedAtMs = query.value(3).toLongLong();
            record.endedAtMs = query.value(4).toLongLong();
            record.measurementDataJson = query.value(5).toString();
            record.resultDataJson = query.value(6).toString();
            record.failureCode = query.value(7).toString();
            record.message = query.value(8).toString();
            result.push_back(record);
        }
        return result;
    }
}