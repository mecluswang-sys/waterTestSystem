#include "gui/OverviewWorker.h"
#include "OverviewData.h"
#include <QTimer>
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
        if (!databaseReady || !raw ||
            (persistenceAge.isValid() && persistenceAge.elapsed() < 1000))
            return;

        constexpr double KgfCm2ToKpa = 98.0665;
        const auto now = std::chrono::system_clock::now();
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
            if (state == 0 || state == 1)
                continue;
            ElectricValve valve;
            valve.id = static_cast<uint16_t>(valveIndex);
            valve.name = "阀" + std::to_string(valveIndex);
            valve.deviceStatus = DeviceStatus::ONLINE;
            if (state == 2)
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

        if (!database.saveAllDeviceData(pressures, meters, valves, pumps))
            emit storageState(QStringLiteral("历史保存失败：%1").arg(QString::fromStdString(database.getLastError())));
        else
            emit storageState(QStringLiteral("历史保存中：%1").arg(databasePath));
        persistenceAge.restart();
    }

    void OverviewWorker::disconnectPlc()
    {
        if (timer)
            timer->stop();
        if (reconnectTimer)
            reconnectTimer->stop();
        if (pending)
            emit result(QStringLiteral("请求结果未知；请核对设备状态，禁止自动重发"));
        pending = false;
        uncertain = false;
        pendingOperation = 0;
        pendingDevice = 0;
        snapshot.clear();
        client.disconnect();
        emit state(false, QStringLiteral("未连接"));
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
            timer->setInterval(500);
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
        revisionAdvanced = false;
        revisionAge.start();
        emit state(true, QStringLiteral("已连接，等待有效快照"));
        timer->start();
        poll();
    }

    bool OverviewWorker::readSnapshot()
    {
        transportFailure = false;
        std::array<unsigned char, 4> before{}, after{};
        QByteArray bytes(OverviewBufferSize, 0);
        QString lastValidationFailure = QStringLiteral("无有效读取结果");
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            if (client.readDB(db, 4, 4, before.data()) != S7PLCClient::Result::SUCCESS)
            {
                transportFailure = true;
                snapshotDiagnostic = QStringLiteral("读取 PLC DB%1 偏移 4 长度 4 失败：%2")
                                         .arg(db)
                                         .arg(QString::fromStdString(client.getLastError()));
                return false;
            }
            if (client.readDB(db, 0, bytes.size(), bytes.data()) != S7PLCClient::Result::SUCCESS)
            {
                transportFailure = true;
                snapshotDiagnostic = QStringLiteral("读取 PLC DB%1 偏移 0 长度 %2 失败：%3")
                                         .arg(db)
                                         .arg(bytes.size())
                                         .arg(QString::fromStdString(client.getLastError()));
                return false;
            }
            if (client.readDB(db, 4, 4, after.data()) != S7PLCClient::Result::SUCCESS)
            {
                transportFailure = true;
                snapshotDiagnostic = QStringLiteral("读取 PLC DB%1 偏移 4 长度 4 失败：%2")
                                         .arg(db)
                                         .arg(QString::fromStdString(client.getLastError()));
                return false;
            }

            const auto *raw = reinterpret_cast<const unsigned char *>(bytes.constData());
            const uint32_t version = overviewUInt(raw, 2);
            const uint32_t beforeRevision = overviewUInt(before.data(), 4);
            const uint32_t headerRevision = overviewUInt(raw + 4, 4);
            const uint32_t tailRevision = overviewUInt(raw + 508, 4);
            const uint32_t revision = overviewUInt(after.data(), 4);

            if (version != 1)
            {
                snapshotDiagnostic = QStringLiteral("桥接协议版本不符：PLC DB%1 的 Buffer[0..1]=%2，C++ 要求 1。请确认周期调用了 FB_WTS_PC_Overview。")
                                         .arg(db)
                                         .arg(version);
                return false;
            }
            if (beforeRevision != revision)
            {
                lastValidationFailure = QStringLiteral("读取期间序号变化，前读=%1、后读=%2")
                                            .arg(beforeRevision)
                                            .arg(revision);
                continue;
            }
            if (revision & 1u)
            {
                lastValidationFailure = QStringLiteral("序号 %1 为奇数，快照仍在写入").arg(revision);
                continue;
            }
            if (headerRevision != revision)
            {
                lastValidationFailure = QStringLiteral("头部序号=%1，当前序号=%2")
                                            .arg(headerRevision)
                                            .arg(revision);
                continue;
            }
            if (tailRevision != revision)
            {
                lastValidationFailure = QStringLiteral("尾部序号=%1，当前序号=%2")
                                            .arg(tailRevision)
                                            .arg(revision);
                continue;
            }
            if (!overviewSnapshotValid(raw, bytes.size(), beforeRevision, revision))
            {
                lastValidationFailure = QStringLiteral("DB%1 的快照布局校验失败，序号=%2").arg(db).arg(revision);
                continue;
            }

            if (!seenRevision)
            {
                lastRevision = revision;
                seenRevision = true;
                revisionAge.restart();
                snapshotDiagnostic = QStringLiteral("已读到有效快照（序号 %1），等待下一周期序号变化；请确认 FB 在 OB1 周期调用。")
                                         .arg(revision);
                return false;
            }
            if (revision != lastRevision)
            {
                lastRevision = revision;
                revisionAdvanced = true;
                revisionAge.restart();
            }
            if (!revisionAdvanced)
            {
                snapshotDiagnostic = QStringLiteral("PLC 快照序号未前进：当前 %1，等待 %2 ms；请检查 FB_WTS_PC_Overview 是否周期调用。")
                                         .arg(revision)
                                         .arg(revisionAge.elapsed());
                return false;
            }
            if (revisionAge.elapsed() > 2000)
            {
                snapshotDiagnostic = QStringLiteral("PLC 快照停止更新：序号 %1 已 %2 ms 未变化（阈值 2000 ms）。")
                                         .arg(revision)
                                         .arg(revisionAge.elapsed());
                return false;
            }

            snapshot = bytes;
            snapshotDiagnostic.clear();
            return true;
        }
        snapshotDiagnostic = QStringLiteral("快照连续重读 3 次仍不一致：%1。请检查 FB 发布逻辑及 Buffer[4..7]/[508..511]。")
                                 .arg(lastValidationFailure);
        return false;
    }

    void OverviewWorker::poll()
    {
        if (!readSnapshot())
        {
            snapshot.clear();
            emit image({}, false);
            emit state(true, snapshotDiagnostic);
            if (pending)
            {
                pending = false;
                uncertain = true;
                emit uncertainChanged(true);
                emit result(QStringLiteral("通信中断，请求结果未知；请核对现场后确认"));
            }
            if (transportFailure)
            {
                timer->stop();
                client.disconnect();
                emit state(false, snapshotDiagnostic + QStringLiteral("；5 秒后重试"));
                reconnectTimer->start();
            }
            return;
        }
        const auto *raw = reinterpret_cast<const unsigned char *>(snapshot.constData());
        persistSnapshot(raw);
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
            if ((pendingOperation == 1 || pendingOperation == 2) && pendingDevice >= 1 && pendingDevice <= 15)
                message = QStringLiteral("S%1：%2").arg(pendingDevice).arg(message);
            emit result(message);
            pendingOperation = 0;
            pendingDevice = 0;
        }
        else if (pending && requestAge.elapsed() > 3000)
        {
            pending = false;
            uncertain = true;
            emit uncertainChanged(true);
            emit result(QStringLiteral("确认超时，结果未知；核对现场后确认，不自动重发"));
        }
        emit state(true, uncertain ? QStringLiteral("结果未知，写入已锁定") : QStringLiteral("在线 / PC 独立请求接口 v1"));
        emit image(snapshot, !pending && !uncertain && raw[405] == 0 &&
                                 overviewUInt(raw + 392, 4) == overviewUInt(raw + 400, 4));
    }

    void OverviewWorker::submit(int operation, int device, double value)
    {
        if (pending || uncertain ||
            !overviewCommandValid(operation, device, value) || !readSnapshot())
        {
            emit result(QStringLiteral("未发送：通信、参数或请求状态不满足"));
            emit image({}, false);
            return;
        }
        const auto *raw = reinterpret_cast<const unsigned char *>(snapshot.constData());
        const auto kind = operation == 3 ? OverviewKind::Regulator : operation == 6 ? OverviewKind::AirValve
                                                                                    : ((operation == 4 || operation == 5) ? OverviewKind::Pump : OverviewKind::BallValve);
        const int group = overviewGroup(kind, device);
        const bool pumpMappingReady = kind != OverviewKind::Pump ||
                                      ((raw[362] & (1u << (device - 1))) != 0);
        if (group < 0 || !pumpMappingReady || !(raw[2] & (1 << group)) || raw[405] != 0 ||
            overviewUInt(raw + 392, 4) != overviewUInt(raw + 400, 4))
        {
            emit result(QStringLiteral("未发送：PLC 未授予该分区 PC 控制权，或上次请求尚未完成"));
            return;
        }
        pendingSequence = overviewUInt(raw + 392, 4) + uint32_t(1);
        const auto request = overviewRequest(operation, device, static_cast<float>(value), pendingSequence);
        if (client.writeDB(db, OverviewRequestOffset, 8, request.data()) != S7PLCClient::Result::SUCCESS ||
            client.writeDB(db, OverviewRequestOffset + 8, 4, request.data() + 8) != S7PLCClient::Result::SUCCESS)
        {
            uncertain = true;
            emit uncertainChanged(true);
            emit image(snapshot, false);
            emit result(QStringLiteral("写入失败，结果未知；已锁定写入，不自动重发"));
            return;
        }
        pending = true;
        pendingOperation = operation;
        pendingDevice = device;
        requestAge.start();
        emit image(snapshot, false);
        emit result(QStringLiteral("请求已提交，等待 PLC 确认"));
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
