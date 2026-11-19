#ifndef WATERTEST_OVERVIEW_WORKER_H
#define WATERTEST_OVERVIEW_WORKER_H

#include "DatabaseManager.h"
#include "S7PLCClient.h"
#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <cstdint>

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
        void submit(int operation, int device, double value);
        void confirmUncertain();

    public slots:
        void poll();

    signals:
        void state(bool connected, QString message);
        void image(QByteArray data, bool commandReady);
        void result(QString message);
        void storageState(QString message);
        void uncertainChanged(bool uncertain);

    private:
        S7PLCClient client;
        int db = 0;
        QTimer *timer = nullptr;
        QTimer *reconnectTimer = nullptr;
        QString plcHost;
        bool transportFailure = false;
        void attemptConnection();
        QByteArray snapshot;
        uint32_t lastRevision = 0;
        bool seenRevision = false;
        bool revisionAdvanced = false;
        bool pending = false;
        bool uncertain = false;
        uint32_t pendingSequence = 0;
        int pendingOperation = 0;
        int pendingDevice = 0;
        QElapsedTimer revisionAge;
        QElapsedTimer requestAge;
        QElapsedTimer persistenceAge;
        QString snapshotDiagnostic;
        DatabaseManager database;
        bool databaseReady = false;
        QString databasePath;
    };
}

#endif
