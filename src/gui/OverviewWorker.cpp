#include "gui/OverviewWorker.h"
#include "OverviewData.h"
#include <QTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <string>
#include <vector>

namespace WaterTest
{
    OverviewWorker::OverviewWorker(QObject *parent) : QObject(parent) {}

    void OverviewWorker::initializePersistence(const QString &path)
    {
        if (databaseReady)
            return;
        databasePath = path;
        databaseReady = database.initialize(databasePath.toStdString());
        emit storageState(databaseReady
                              ? QStringLiteral("历史保存中：%1").arg(databasePath)
                              : QStringLiteral("历史保存不可用：%1").arg(QString::fromStdString(database.getLastError())));
    }

    void OverviewWorker::persistSnapshot(const unsigned char *raw)
    {
        if (!databaseReady || !raw)
            return;

        const auto now = std::chrono::system_clock::now();
        const qint64 receivedAtMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                        now.time_since_epoch())
                                        .count();
        const uint32_t revision = overviewUInt(raw + 4, 4);
        if (revision == 0 || revision == lastPersistedRevision)
            return;
        lastPersistedRevision = revision;

        constexpr double KgfCm2ToKpa = 98.0665;
        std::vector<PressureSensor> pressures;
        std::vector<FlowMeter> meters;
        std::vector<ElectricValve> valves;
        std::vector<FrequencyPump> pumps;
        pressures.reserve(18);
        meters.reserve(3);
        valves.reserve(15);
        pumps.reserve(2);

        for (int index = 0; index < 18; ++index)
        {
            const int offset = 16 + index * 8;
            PressureSensor sensor;
            sensor.id = static_cast<uint16_t>(index + 1);
            sensor.pressure = static_cast<float>(overviewReal(raw + offset) * KgfCm2ToKpa);
            sensor.status = raw[offset + 4] ? DeviceStatus::ONLINE : raw[offset + 5] == 2 || raw[offset + 5] == 3 ? DeviceStatus::OFFLINE
                                                                                                                  : DeviceStatus::FAULT;
            sensor.timestamp = now;
            pressures.push_back(sensor);
        }

        for (int index = 0; index < 3; ++index)
        {
            const int flowOffset = 16 + (21 + index) * 8;
            const int temperatureOffset = 16 + (18 + index) * 8;
            FlowMeter meter;
            meter.id = static_cast<uint16_t>(25 + index);
            meter.name = "流量计" + std::to_string(meter.id);
            meter.flowRate = overviewReal(raw + flowOffset);
            meter.unitCode = 3;
            meter.unitLabel = "m³/h";
            meter.status = raw[flowOffset + 4] ? DeviceStatus::ONLINE : raw[flowOffset + 5] == 7 ? DeviceStatus::FAULT
                                                                                                 : DeviceStatus::OFFLINE;
            if (raw[temperatureOffset + 4])
                meter.temperature = overviewReal(raw + temperatureOffset);
            meter.timestamp = now;
            meters.push_back(meter);
        }

        for (int valveIndex = 1; valveIndex <= 15; ++valveIndex)
        {
            const int offset = 208 + (valveIndex - 1) * 2;
            const uint8_t state = raw[offset];
            ElectricValve valve;
            valve.id = static_cast<uint16_t>(valveIndex);
            valve.name = "阀" + std::to_string(valveIndex);
            valve.deviceStatus = DeviceStatus::ONLINE;
            if (state == 0)
            {
                valve.status = ValveStatus::FAULT;
                valve.deviceStatus = DeviceStatus::OFFLINE;
            }
            else if (state == 1)
            {
                valve.status = raw[336 + valveIndex - 1] ? ValveStatus::OPENING : ValveStatus::FAULT;
                valve.openingDegree = raw[336 + valveIndex - 1] ? 50 : 0;
            }
            else if (state == 2)
            {
                valve.status = ValveStatus::CLOSED;
                valve.openingDegree = 0;
            }
            else if (state == 3)
            {
                valve.status = ValveStatus::OPEN;
                valve.openingDegree = 100;
            }
            else
            {
                valve.status = ValveStatus::FAULT;
                valve.deviceStatus = DeviceStatus::FAULT;
            }
            if (raw[offset + 1] != 0)
            {
                valve.status = ValveStatus::FAULT;
                valve.deviceStatus = DeviceStatus::FAULT;
            }
            valve.timestamp = now;
            valves.push_back(valve);
        }

        for (int index = 0; index < 2; ++index)
        {
            const uint8_t stateBits = raw[352 + index];
            if ((raw[362] & (1u << index)) == 0)
                continue;
            FrequencyPump pump;
            pump.id = static_cast<uint16_t>(index + 1);
            pump.name = index == 0 ? "小泵" : "大泵";
            pump.isRunning = (stateBits & 0x01u) != 0;
            pump.status = DeviceStatus::ONLINE;
            pump.frequency = overviewReal(raw + 354 + index * 4);
            pump.timestamp = now;
            pumps.push_back(pump);
        }

        const QByteArray completeSnapshot(reinterpret_cast<const char *>(raw), OverviewBufferSize);
        const auto index = overviewAutoTestIndex(raw);
        if (!database.saveOverviewSnapshot(completeSnapshot, receivedAtMs, revision, index.runId,
                                           index.state, index.subStep, index.result) ||
            !database.saveAllDeviceData(pressures, meters, valves, pumps))
            emit storageState(QStringLiteral("历史保存失败：%1").arg(QString::fromStdString(database.getLastError())));
        else
            emit storageState(QStringLiteral("历史保存中：%1").arg(databasePath));
        persistAutoTestIndex(raw, receivedAtMs);
    }

    void OverviewWorker::persistAutoTestIndex(const unsigned char *raw, qint64 receivedAtMs)
    {
        if (!databaseReady)
            return;
        const auto index = overviewAutoTestIndex(raw);
        const auto runIdNumber = index.runId;
        const int state = index.state;
        const int subStep = index.subStep;
        const int resultCode = index.result;
        if (runIdNumber == 0 || state == 0)
            return;
        const QString line = QStringLiteral("DN%1").arg(index.line);
        const QString runId = QStringLiteral("%1-%2").arg(line).arg(runIdNumber);
        if (runId != persistedRunId)
        {
            TestRunRecord run;
            run.id = runId;
            run.model = line;
            run.fixtureId = QStringLiteral("CLAMP_%1").arg(line);
            run.operatorId = QStringLiteral("PLC");
            run.recipeVersion = QStringLiteral("PLC");
            run.startedAtMs = receivedAtMs;
            if (!database.createTestRun(run))
            {
                TestRunRecord existing;
                if (!database.queryTestRun(runId, existing))
                {
                    emit storageState(QStringLiteral("自动测试索引失败：%1")
                                          .arg(QString::fromStdString(database.getLastError())));
                    return;
                }
                if (existing.status != QStringLiteral("RUNNING"))
                    return;
            }
            persistedRunId = runId;
            persistedStageKey.clear();
            persistedAutoState = 0;
        }
        auto stageFor = [](int value) -> QString
        {
            switch (value)
            {
            case 4:
                return QStringLiteral("high_pressure_open");
            case 5:
                return QStringLiteral("high_pressure_leak");
            case 9:
                return QStringLiteral("low_pressure_open");
            case 10:
                return QStringLiteral("low_pressure_leak");
            case 11:
                return QStringLiteral("cv_calculation");
            default:
                return {};
            }
        };
        if (state <= 13)
        {
            const QString stageKey = stageFor(state);
            if (!stageKey.isEmpty())
            {
                if (stageKey != persistedStageKey)
                {
                    if (!persistedStageKey.isEmpty() && persistedStageStartMs > 0)
                    {
                        TestStageRecord previous;
                        previous.runId = persistedRunId;
                        previous.stageKey = persistedStageKey;
                        previous.status = QStringLiteral("PENDING");
                        previous.startedAtMs = persistedStageStartMs;
                        previous.endedAtMs = receivedAtMs;
                        database.saveTestStage(previous);
                    }
                    persistedStageKey = stageKey;
                    persistedStageStartMs = receivedAtMs;
                }
                TestStageRecord stage;
                stage.runId = persistedRunId;
                stage.stageKey = persistedStageKey;
                stage.status = QStringLiteral("RUNNING");
                stage.startedAtMs = persistedStageStartMs;
                stage.message = QStringLiteral("State %1/SubStep %2").arg(state).arg(subStep);
                if (!database.saveTestStage(stage))
                    emit storageState(QStringLiteral("阶段索引失败：%1")
                                          .arg(QString::fromStdString(database.getLastError())));
            }
        }
        if (index.hasFinalResult() && state != persistedAutoState)
        {
            static const QStringList statuses = {QString(), QStringLiteral("PASS"), QStringLiteral("FAIL"),
                                                 QStringLiteral("ABORT"), QStringLiteral("FAULT")};
            const QString finalStatus = statuses[resultCode];
            if (!persistedStageKey.isEmpty() && persistedStageStartMs > 0)
            {
                TestStageRecord stage;
                stage.runId = persistedRunId;
                stage.stageKey = persistedStageKey;
                stage.status = QStringLiteral("PENDING");
                stage.startedAtMs = persistedStageStartMs;
                stage.endedAtMs = receivedAtMs;
                database.saveTestStage(stage);
            }
            if (!database.finishTestRun(persistedRunId, finalStatus, receivedAtMs,
                                        QStringLiteral("PLC State %1/SubStep %2").arg(state).arg(subStep)))
            {
                emit storageState(QStringLiteral("测试结果保存失败：%1")
                                      .arg(QString::fromStdString(database.getLastError())));
                return;
            }
        }
        if (index.hasFinalResult())
            persistedAutoState = state;
    }

    void OverviewWorker::queryAutoTestRecords(const QString &runId, const QString &line, const QString &productModel)
    {
        QJsonObject payload;
        payload["filter_line"] = line;
        payload["filter_model"] = productModel;
        QJsonArray runs;
        if (!databaseReady)
        {
            payload["error"] = QStringLiteral("历史数据库未就绪");
            emit autoTestRecords(payload);
            return;
        }
        QJsonArray productModels;
        for (const auto &model : database.queryTestRunProductModels(line))
            productModels.append(model);
        payload["product_models"] = productModels;
        const auto recent = database.queryTestRuns(50, line, productModel);
        for (const auto &run : recent)
        {
            QJsonObject item;
            item["id"] = run.id;
            item["line"] = run.model;
            item["product_model"] = run.productModel;
            item["status"] = run.status;
            item["started_at_ms"] = static_cast<double>(run.startedAtMs);
            item["ended_at_ms"] = static_cast<double>(run.endedAtMs);
            runs.append(item);
        }
        payload["runs"] = runs;
        QString selected = runId;
        if (!selected.isEmpty() && std::none_of(recent.begin(), recent.end(), [&selected](const TestRunRecord &run)
                                                { return run.id == selected; }))
            selected.clear();
        if (selected.isEmpty() && !recent.empty())
            selected = recent.front().id;
        if (!selected.isEmpty())
        {
            TestRunRecord run;
            if (database.queryTestRun(selected, run))
            {
                QJsonArray stages;
                for (const auto &stage : database.queryTestStages(selected))
                {
                    QJsonObject item;
                    item["key"] = stage.stageKey;
                    item["status"] = stage.status;
                    item["started_at_ms"] = static_cast<double>(stage.startedAtMs);
                    item["ended_at_ms"] = static_cast<double>(stage.endedAtMs);
                    item["measurement"] = stage.measurementDataJson;
                    item["result_data"] = stage.resultDataJson;
                    item["failure_code"] = stage.failureCode;
                    item["message"] = stage.message;
                    stages.append(item);
                }
                QJsonObject summary;
                summary["id"] = run.id;
                summary["line"] = run.model;
                summary["product_model"] = run.productModel;
                summary["status"] = run.status;
                summary["started_at_ms"] = static_cast<double>(run.startedAtMs);
                summary["ended_at_ms"] = static_cast<double>(run.endedAtMs);
                summary["message"] = run.summary;
                summary["stages"] = stages;
                bool runNumberValid = false;
                const QString runPrefix = run.model + QLatin1Char('-');
                const quint32 runNumber = run.id.startsWith(runPrefix)
                                              ? run.id.mid(runPrefix.size()).toUInt(&runNumberValid)
                                              : 0;
                int snapshotCount = -1;
                if (runNumberValid && runNumber != 0)
                {
                    const int lineNumber = run.model.mid(2).toInt();
                    const auto snapshots = database.queryOverviewSnapshots(
                        runNumber, run.startedAtMs,
                        run.endedAtMs > 0 ? run.endedAtMs : QDateTime::currentMSecsSinceEpoch());
                    snapshotCount = static_cast<int>(std::count_if(snapshots.begin(), snapshots.end(),
                                                                   [lineNumber](const OverviewSnapshotRecord &frame)
                                                                   {
                                                                       return frame.snapshot.size() == OverviewBufferSize &&
                                                                              overviewAutoTestIndex(reinterpret_cast<const unsigned char *>(frame.snapshot.constData())).line == lineNumber;
                                                                   }));
                }
                summary["snapshot_count"] = snapshotCount;
                payload["selected"] = summary;
            }
        }
        emit autoTestRecords(payload);
    }

    void OverviewWorker::disconnectPlc()
    {
        if (timer)
            timer->stop();
        if (reconnectTimer)
            reconnectTimer->stop();
        if (pending)
        {
            if (pendingLifetimeCommand)
                emit lifetimeCommandStatus(pendingDevice, QStringLiteral("PLC 通信中断，请求结果未知"));
            uncertain = true;
            emit uncertainChanged(true);
            emit result(QStringLiteral("请求结果未知；请核对设备状态，禁止自动重发"));
        }
        discardCommands(QStringLiteral("PLC 连接已关闭"));
        pending = false;
        pendingOperation = 0;
        pendingDevice = 0;
        snapshot.clear();
        client.disconnect();
        emit state(false, QString());
        emit image({}, false);
    }

    void OverviewWorker::connectPlc(const QString &host, int number, const QString &path)
    {
        disconnectPlc();
        if (host.trimmed().isEmpty() || number < 1 || number > 65535)
        {
            emit state(false, QStringLiteral("system.conf 中的 PLC IP 或桥接 DB 号未配置"));
            return;
        }
        db = number;
        plcHost = host.trimmed();
        initializePersistence(path);
        if (!timer)
        {
            timer = new QTimer(this);
            timer->setInterval(100);
            connect(timer, &QTimer::timeout, this, &OverviewWorker::poll);
            reconnectTimer = new QTimer(this);
            reconnectTimer->setSingleShot(true);
            reconnectTimer->setInterval(5000);
            connect(reconnectTimer, &QTimer::timeout, this, &OverviewWorker::attemptConnection);
        }
        attemptConnection();
    }

    void OverviewWorker::attemptConnection()
    {
        emit state(false, QStringLiteral("正在连接 PLC…"));
        S7PLCClient::ConnectionParams params;
        params.ipAddress = plcHost.toStdString();
        params.timeout = 1500;
        if (!client.connect(params))
        {
            emit state(false, QStringLiteral("连接失败，5 秒后重试：%1").arg(QString::fromStdString(client.getLastError())));
            reconnectTimer->start();
            return;
        }
        seenRevision = false;
        inconsistentAge.invalidate();
        revisionAge.start();
        emit state(true, QStringLiteral("等待首帧数据"));
        timer->start();
        poll();
    }

    bool OverviewWorker::readSnapshot()
    {
        transportFailure = false;
        readOverlap = false;
        uint32_t lastHeaderRevision = 0;
        uint32_t lastTailRevision = 0;
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            QByteArray bytes(OverviewBufferSize, 0);
            if (client.readDB(db, 0, bytes.size(), reinterpret_cast<unsigned char *>(bytes.data())) != S7PLCClient::Result::SUCCESS)
            {
                transportFailure = true;
                snapshotDiagnostic = QStringLiteral("读取 PLC DB%1 偏移 0 长度 %2 失败：%3")
                                         .arg(db)
                                         .arg(bytes.size())
                                         .arg(QString::fromStdString(client.getLastError()));
                return false;
            }

            const auto *raw = reinterpret_cast<const unsigned char *>(bytes.constData());
            const uint32_t version = overviewUInt(raw, 2);
            const uint32_t headerRevision = overviewUInt(raw + 4, 4);
            const uint32_t tailRevision = overviewUInt(raw + 508, 4);
            if (version != 1)
            {
                snapshotDiagnostic = QStringLiteral("桥接协议版本不符：PLC DB%1 的 Buffer[0..1]=%2，C++ 要求 1。请确认周期调用了 FB_WTS_PC_Overview。")
                                         .arg(db)
                                         .arg(version);
                return false;
            }
            if (!overviewSnapshotValid(raw, bytes.size(), headerRevision, tailRevision))
            {
                lastHeaderRevision = headerRevision;
                lastTailRevision = tailRevision;
                continue;
            }

            inconsistentAge.invalidate();
            if (!seenRevision || headerRevision != lastRevision)
            {
                lastRevision = headerRevision;
                seenRevision = true;
                revisionAge.restart();
            }
            else if (revisionAge.elapsed() > 2000)
            {
                snapshotDiagnostic = QStringLiteral("PLC 快照序号 %1 超过 2 秒未更新")
                                         .arg(headerRevision);
                return false;
            }

            snapshot = bytes;
            snapshotDiagnostic.clear();
            return true;
        }

        readOverlap = true;
        if (!inconsistentAge.isValid())
            inconsistentAge.start();
        snapshotDiagnostic = inconsistentAge.elapsed() < 2000
                                 ? QStringLiteral("PLC 正在同步数据")
                                 : QStringLiteral("PLC 数据持续不一致：头=%1，尾=%2")
                                       .arg(lastHeaderRevision)
                                       .arg(lastTailRevision);
        return false;
    }

    bool OverviewWorker::readCommandSnapshot()
    {
        return readSnapshot() || (transientSnapshotOverlap() && readSnapshot());
    }

    bool OverviewWorker::transientSnapshotOverlap() const
    {
        return readOverlap && !snapshot.isEmpty() && inconsistentAge.elapsed() < 2000 && revisionAge.elapsed() < 2000;
    }

    void OverviewWorker::poll()
    {
        if (!readSnapshot())
        {
            const bool transientOverlap = transientSnapshotOverlap();
            if (transientOverlap)
            {
                emit snapshotDeferred();
            }
            else
            {
                snapshot.clear();
                emit image({}, false);
                if (!transportFailure)
                    emit state(true, snapshotDiagnostic);
            }
            const bool requestTimedOut = pending && requestAge.isValid() && requestAge.elapsed() > 3000;
            if (pending && (transportFailure || requestTimedOut))
            {
                if (pendingLifetimeCommand)
                    emit lifetimeCommandStatus(pendingDevice, QStringLiteral("PLC 确认超时或通信中断，结果未知"));
                pending = false;
                uncertain = true;
                emit uncertainChanged(true);
                emit result(transportFailure
                                ? QStringLiteral("PLC 通信中断，请核对现场后确认请求结果；不会自动重发")
                                : QStringLiteral("等待 PLC 确认超时，请核对现场后确认请求结果；不会自动重发"));
            }
            if (transportFailure)
            {
                timer->stop();
                client.disconnect();
                emit state(false, snapshotDiagnostic + QStringLiteral("；5 秒后重试"));
                reconnectTimer->start();
            }
            if (!transientOverlap || uncertain)
                discardCommands(uncertain ? QStringLiteral("上次请求结果未知") : snapshotDiagnostic);
            return;
        }
        const auto *raw = reinterpret_cast<const unsigned char *>(snapshot.constData());
        persistSnapshot(raw);
        for (const int device : {25, 50, 100})
            persistLifetimeCount(raw, device);
        if (pending && overviewUInt(raw + OverviewAckOffset, 4) == pendingSequence && raw[405] == 0)
        {
            pending = false;
            static const QStringList results = {
                QStringLiteral("PLC 已接收；实际动作以反馈为准"), QStringLiteral("PLC 拒绝：无控制许可或控制权交接"),
                QStringLiteral("PLC 拒绝：参数错误"), QStringLiteral("PLC 拒绝：设备条件不满足"),
                QStringLiteral("PLC 拒绝：阀门正在动作，先停止"), QStringLiteral("PLC 拒绝：接口版本不符"),
                QStringLiteral("PLC 拒绝：旧版阀许可条件未满足，请更新 PLC 程序"),
                QStringLiteral("PLC 拒绝：SR40 网络/设备未就绪"),
                QStringLiteral("PLC 拒绝：该阀反馈无效或限位冲突"),
                QStringLiteral("PLC 拒绝：该阀 MoveTimeout 未配置"),
                QStringLiteral("PLC 拒绝：该阀存在 FaultCode，请先排故并复位")};
            QString message = raw[404] < results.size() ? results[raw[404]] : QStringLiteral("PLC 返回未知结果码");
            if (pendingOperation == 9 && raw[404] == 0)
                message = QStringLiteral("DN%1 四项参数已下发，PLC 已确认").arg(pendingDevice);
            if (pendingOperation == 10 && raw[404] == 0)
                message = QStringLiteral("寿命测试计数决策已下发，等待 HMI 启动流程继续");
            if (pendingLifetimeCommand)
            {
                if (raw[404] == 0)
                    message = pendingOperation == 9 ? QStringLiteral("PLC 已确认寿命参数，启动状态以 PLC 回显为准")
                                                    : QStringLiteral("PLC 已接收停止请求，运行状态以 PLC 回显为准");
                emit lifetimeCommandStatus(pendingDevice, message);
            }
            if ((pendingOperation == 1 || pendingOperation == 2) && pendingDevice >= 1 && pendingDevice <= 15)
                message = QStringLiteral("S%1：%2").arg(pendingDevice).arg(message);
            emit result(message);
            pendingOperation = 0;
            pendingDevice = 0;
        }
        else if (pending && requestAge.elapsed() > 3000)
        {
            if (pendingLifetimeCommand)
                emit lifetimeCommandStatus(pendingDevice, QStringLiteral("PLC 确认超时，结果未知"));
            pending = false;
            uncertain = true;
            emit uncertainChanged(true);
            emit result(QStringLiteral("确认超时，结果未知；核对现场后确认，不自动重发"));
        }
        emit state(true, uncertain ? QStringLiteral("上次请求结果未知，写入已锁定") : QString());
        const bool ackUninitialized = raw[405] == 0 && overviewUInt(raw + OverviewAckOffset, 4) == 0;
        const bool mailboxIdle = raw[405] == 0 && (ackUninitialized || overviewUInt(raw + 392, 4) == overviewUInt(raw + OverviewAckOffset, 4));
        emit image(snapshot, !pending && !uncertain && mailboxIdle,
                   uncertain ? QStringLiteral("上次本机请求结果未知，需核对现场") : pending ? QStringLiteral("本机请求已提交，等待 PLC 确认")
                                                                                            : QString());
        if (uncertain)
            discardCommands(QStringLiteral("上次请求结果未知"));
        else if (!pending && mailboxIdle && !commands.isEmpty())
            sendCommand(commands.dequeue());
    }

    bool OverviewWorker::persistLifetimeCount(const unsigned char *raw, int device)
    {
        const auto job = overviewLifetimeJobId(raw, device);
        if (job == 0)
            return true;
        const auto count = overviewLifetimeStatus(raw, device).count;
        auto &saved = savedLifetimeCounts[device == 25 ? 0 : device == 50 ? 1
                                                                          : 2];
        if (saved.first == job && saved.second == count)
            return true;
        if (!databaseReady || !database.recordLifetimeJobCount(QStringLiteral("DN%1").arg(device), job, count))
        {
            emit storageState(QStringLiteral("DN%1 寿命累计未入库：请核对作业 %2 和项目数据库").arg(device).arg(job));
            return false;
        }
        saved = {job, count};
        return true;
    }

    bool OverviewWorker::readLifetimeHistory(int device, const QString &productModel, quint32 &count)
    {
        QVariant stored;
        if (!databaseReady || !readCommandSnapshot() ||
            !persistLifetimeCount(reinterpret_cast<const unsigned char *>(snapshot.constData()), device) ||
            !database.queryLifetimeCount(QStringLiteral("DN%1").arg(device), productModel, stored))
            return false;
        count = stored.toUInt();
        return true;
    }

    void OverviewWorker::submit(int operation, int device, double value, const DN25Targets *targets,
                                const OverviewLifetimeSettings *lifetime, const QString &productModel, bool resumeLifetime,
                                const OverviewMeasureSettings *measure)
    {
        const Command command{operation, device, value, targets ? std::optional{*targets} : std::nullopt,
                              lifetime ? std::optional{*lifetime} : std::nullopt, productModel, resumeLifetime,
                              measure ? std::optional{*measure} : std::nullopt};
        if (uncertain)
        {
            reportCommand(command, QStringLiteral("未发送：上次请求结果未知，需核对现场"));
            return;
        }
        if ((operation == 9) != (targets != nullptr) ||
            (targets && !overviewTargetsValid(device, *targets)) ||
            !overviewCommandValid(operation, device, value))
        {
            reportCommand(command, QStringLiteral("未发送：设备或给定无效"));
            return;
        }
        if (!timer || !timer->isActive())
        {
            reportCommand(command, QStringLiteral("未发送：PLC 未连接"));
            return;
        }
        commands.enqueue(command);
        reportCommand(command, QStringLiteral("请求已排队，待发送 %1 笔").arg(commands.size()));
    }

    void OverviewWorker::reportCommand(const Command &command, const QString &message)
    {
        emit result(message);
        if (command.lifetime || command.operation == 13)
            emit lifetimeCommandStatus(command.device, message);
    }

    void OverviewWorker::discardCommands(const QString &reason)
    {
        const auto message = QStringLiteral("未发送：%1，已取消排队的 %2 笔请求").arg(reason).arg(commands.size());
        while (!commands.isEmpty())
            reportCommand(commands.dequeue(), message);
    }

    void OverviewWorker::sendCommand(const Command &command)
    {
        const auto &[operation, device, value, targets, lifetime, productModel, resumeLifetime, measure] = command;
        const auto report = [this, &command](const QString &message)
        { reportCommand(command, message); };
        const auto *raw = reinterpret_cast<const unsigned char *>(snapshot.constData());
        if (measure)
        {
            unsigned char capability[4]{};
            if (client.readDB(db, OverviewMeasureCapabilityOffset, sizeof(capability), capability) != S7PLCClient::Result::SUCCESS ||
                overviewUInt(capability, 4) != OverviewMeasureCapability)
            {
                report(QStringLiteral("未发送：PLC 测量配方扩展不可用"));
                return;
            }
        }
        if (lifetime && overviewUInt(raw + OverviewLifetimeStatusOffset, 4) != OverviewLifetimeJobCapability)
        {
            report(QStringLiteral("未发送：PLC 尚未启用新版寿命作业接口"));
            return;
        }
        if ((lifetime || operation == 10 || operation == 13) && !overviewLifetimeStatus(raw, device).available)
        {
            report(QStringLiteral("未发送：PLC 未接入 DN%1 寿命循环").arg(device));
            return;
        }
        const auto kind = operation == 3 ? OverviewKind::Regulator : operation == 6                                                                                             ? OverviewKind::AirValve
                                                                 : (operation == 7 || operation == 9 || operation == 10 || (operation == 11 && device != 1) || operation == 13) ? OverviewKind::Bench
                                                                                                                                                                                : ((operation == 4 || operation == 5 || operation == 8 || operation == 11 || operation == 12) ? OverviewKind::Pump : OverviewKind::BallValve);
        // 泵映射位仅用于显示诊断，不能阻断手动启动/停止请求。
        if (targets && !overviewTargetsAvailable(raw, device))
        {
            report(QStringLiteral("未发送：PLC 不支持 DN%1 四项配方接口").arg(device));
            return;
        }
        const int group = overviewGroup(kind, device);
        if (group < 0)
        {
            report(QStringLiteral("未发送：设备没有对应的命令分区"));
            return;
        }
        if (operation == 7 && !overviewBenchInterfaceAvailable(raw, device))
        {
            report(QStringLiteral("未发送：夹装台输出待接入"));
            return;
        }
        if (kind == OverviewKind::BallValve && (operation == 2 || value != 0) && raw[336 + device - 1] != 0)
        {
            report(QStringLiteral("未发送：球阀正在动作"));
            return;
        }
        pendingSequence = overviewUInt(raw + 400, 4) == 0
                              ? uint32_t(1)
                              : overviewUInt(raw + 392, 4) + uint32_t(1);
        const auto write = [this](int offset, int size, const unsigned char *bytes)
        { return client.writeDB(db, offset, size, bytes) == S7PLCClient::Result::SUCCESS; };
        quint32 job = 0;
        quint32 startingCount = 0;
        if (lifetime)
        {
            const auto line = QStringLiteral("DN%1").arg(device);
            QVariant stored;
            if (!databaseReady || !persistLifetimeCount(raw, device) ||
                (resumeLifetime && !database.queryLifetimeCount(line, productModel, stored)) ||
                !database.createLifetimeJob(line, productModel, job))
            {
                report(QStringLiteral("未发送：无法保存或核对本地寿命作业"));
                return;
            }
            startingCount = stored.toUInt();
        }
        const bool sent = (!measure || writeOverviewMeasureSettings(pendingSequence, *measure, write)) &&
                          (lifetime ? writeOverviewLifetimeJobRequest(device, pendingSequence, *targets, *lifetime, job, startingCount, write)
                                    : writeOverviewRequest(operation, device, static_cast<float>(value), pendingSequence, targets ? &*targets : nullptr, write));
        if (!sent)
        {
            uncertain = true;
            emit uncertainChanged(true);
            emit image(snapshot, false, QStringLiteral("上次本机请求结果未知，需核对现场"));
            report(QStringLiteral("写入失败，结果未知；已锁定写入，不自动重发"));
            discardCommands(QStringLiteral("上次请求结果未知"));
            return;
        }
        pending = true;
        pendingOperation = operation;
        pendingDevice = device;
        pendingLifetimeCommand = lifetime.has_value() || operation == 13;
        requestAge.start();
        emit image(snapshot, false, QStringLiteral("本机请求已提交，等待 PLC 确认"));
        report(QStringLiteral("请求已提交，等待 PLC 确认"));
    }

    void OverviewWorker::confirmUncertain()
    {
        if (!uncertain || !readSnapshot())
        {
            emit result(QStringLiteral("无法解除锁定：PLC 快照无效，请等待连接恢复"));
            return;
        }
        const auto *raw = reinterpret_cast<const unsigned char *>(snapshot.constData());
        if (raw[405] != 0 || overviewUInt(raw + 392, 4) != overviewUInt(raw + 400, 4))
        {
            emit result(QStringLiteral("无法解除锁定：PLC 请求尚未完成"));
            return;
        }
        uncertain = false;
        pendingOperation = 0;
        pendingDevice = 0;
        emit uncertainChanged(false);
        emit result(QStringLiteral("已确认现场状态；未自动重发请求"));
        poll();
    }
}
