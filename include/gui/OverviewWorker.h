#ifndef WATERTEST_OVERVIEW_WORKER_H
#define WATERTEST_OVERVIEW_WORKER_H

#include "DatabaseManager.h"
#include "OverviewData.h"
#include "S7PLCClient.h"
#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QQueue>
#include <QString>
#include <cstdint>
#include <QJsonObject>
#include <optional>

class QTimer;

namespace WaterTest
{
    class OverviewWorker : public QObject
    {
        Q_OBJECT
    public:
        explicit OverviewWorker(QObject *parent = nullptr);

        void initializePersistence(const QString &path);
        void persistSnapshot(const unsigned char *raw);
        void disconnectPlc();
        void connectPlc(const QString &host, int number, const QString &databasePath);
        bool readSnapshot();
        bool readLifetimeHistory(int device, const QString &productModel, quint32 &count);
        void submit(int operation, int device, double value, const DN25Targets *targets = nullptr,
                    const OverviewLifetimeSettings *lifetime = nullptr, const QString &productModel = {},
                    bool resumeLifetime = false, const OverviewMeasureSettings *measure = nullptr);
        void confirmUncertain();
        void queryAutoTestRecords(const QString &runId = QString(), const QString &line = QString(),
                                  const QString &productModel = QString());

    public slots:
        void poll();

    signals:
        void state(bool connected, QString message);
        void image(QByteArray data, bool commandReady, QString localRequestState = {});
        void snapshotDeferred();
        void result(QString message);
        void lifetimeCommandStatus(int device, QString message);
        void storageState(QString message);
        void uncertainChanged(bool uncertain);
        void autoTestRecords(QJsonObject records);

    private:
        struct Command
        {
            int operation;
            int device;
            double value;
            std::optional<DN25Targets> targets;
            std::optional<OverviewLifetimeSettings> lifetime;
            QString productModel;
            bool resumeLifetime;
            std::optional<OverviewMeasureSettings> measure;
        };

        QQueue<Command> commands;
        void sendCommand(const Command &command);
        void reportCommand(const Command &command, const QString &message);
        void discardCommands(const QString &reason);
        bool transientSnapshotOverlap() const;
        S7PLCClient client;
        int db = 0;
        QTimer *timer = nullptr;
        QTimer *reconnectTimer = nullptr;
        QString plcHost;
        bool transportFailure = false;
        bool readOverlap = false;
        bool readCommandSnapshot();
        void attemptConnection();
        QByteArray snapshot;
        uint32_t lastRevision = 0;
        uint32_t lastPersistedRevision = 0;
        bool seenRevision = false;
        bool pending = false;
        bool uncertain = false;
        uint32_t pendingSequence = 0;
        int pendingOperation = 0;
        int pendingDevice = 0;
        bool pendingLifetimeCommand = false;
        QElapsedTimer revisionAge;
        QElapsedTimer inconsistentAge;
        QElapsedTimer requestAge;
        QElapsedTimer persistenceAge;
        QString snapshotDiagnostic;
        DatabaseManager database;
        bool databaseReady = false;
        std::array<std::pair<quint32, quint32>, 3> savedLifetimeCounts{};
        bool persistLifetimeCount(const unsigned char *raw, int device);
        QString databasePath;
        quint32 persistedAutoRunId = 0;
        QString persistedRunId;
        QString persistedStageKey;
        qint64 persistedStageStartMs = 0;
        int persistedAutoState = 0;
        void persistAutoTestIndex(const unsigned char *raw, qint64 receivedAtMs);
    };
}

#endif
