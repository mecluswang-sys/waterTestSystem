/**
 * @file main.cpp
 * @brief Water Medium Test System Main Program
 * @description Single-PC overview and data logging application for a Siemens PLC bridge
 */

#include "gui/PipelineOverview.h"
#include "ConfigManager.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QDebug>
#include <QDir>
#include <exception>
#include <fstream>
#include <iostream>
#include <ctime>
#include <sstream>
#include <algorithm>
#include <mutex>

using namespace WaterTest;

static std::ofstream g_crashLog;
static std::ofstream g_runtimeLog;
static std::mutex g_logMutex;

static void writeCrashLog(const char *msg)
{
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (!g_crashLog.is_open())
    {
        QDir().mkpath("deploy/logs");
        g_crashLog.open("deploy/logs/crash.log", std::ios::app);
    }
    if (g_crashLog.is_open())
    {
        std::time_t t = std::time(nullptr);
        char buf[32]{};
        std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", std::localtime(&t));
        g_crashLog << "[" << buf << "] " << msg << std::endl;
        g_crashLog.flush();
    }
    std::cerr << msg << std::endl;
}

static void writeRuntimeLog(const char *msg)
{
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (!g_runtimeLog.is_open())
    {
        QDir().mkpath("deploy/logs");
        g_runtimeLog.open("deploy/logs/runtime.log", std::ios::app);
    }
    if (g_runtimeLog.is_open())
    {
        std::time_t t = std::time(nullptr);
        char buf[32]{};
        std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", std::localtime(&t));
        g_runtimeLog << "[" << buf << "] " << msg << std::endl;
        g_runtimeLog.flush();
    }
    std::cout << msg << std::endl;
}

static void terminateHandler()
{
    const char *msg = "[CRASH] std::terminate called";
    if (auto eptr = std::current_exception())
    {
        try
        {
            std::rethrow_exception(eptr);
        }
        catch (const std::exception &e)
        {
            static char buf[512];
            snprintf(buf, sizeof(buf), "[CRASH] Unhandled exception: %s", e.what());
            writeCrashLog(buf);
        }
        catch (...)
        {
            writeCrashLog("[CRASH] Unhandled unknown exception");
        }
    }
    else
    {
        writeCrashLog(msg);
    }
    std::abort();
}

static void qtMessageHandler(QtMsgType type, const QMessageLogContext &, const QString &msg)
{
    const std::string s = msg.toStdString();
    switch (type)
    {
    case QtDebugMsg:
        writeRuntimeLog((std::string("[Qt DEBUG] ") + s).c_str());
        break;
    case QtInfoMsg:
        writeRuntimeLog((std::string("[Qt INFO] ") + s).c_str());
        break;
    case QtWarningMsg:
        writeRuntimeLog((std::string("[Qt WARN] ") + s).c_str());
        break;
    case QtFatalMsg:
        writeRuntimeLog((std::string("[Qt FATAL] ") + s).c_str());
        writeCrashLog((std::string("[Qt FATAL] ") + s).c_str());
        std::abort();
    case QtCriticalMsg:
        writeRuntimeLog((std::string("[Qt CRITICAL] ") + s).c_str());
        writeCrashLog((std::string("[Qt CRITICAL] ") + s).c_str());
        break;
    default:
        break;
    }
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    // Install crash handlers early
    std::set_terminate(terminateHandler);
    qInstallMessageHandler(qtMessageHandler);
    writeCrashLog("[INFO] Application started");
    const bool configOk = ConfigManager::getInstance().loadConfig("config/system.conf");
    qInfo() << "[Config] load config/system.conf" << (configOk ? "OK" : "FAIL");

    app.setApplicationName("Water Test System");
    app.setApplicationVersion(WATERTEST_VERSION);
    app.setOrganizationName("WaterTest");

    // Parse command line arguments
    QCommandLineParser parser;
    parser.setApplicationDescription("Water Test System - Siemens PLC overview and data logging");
    parser.addHelpOption();
    parser.addVersionOption();

    parser.process(app);

    if (!parser.positionalArguments().isEmpty())
    {
        qCritical() << "Unexpected positional arguments:" << parser.positionalArguments();
        return 2;
    }

    QApplication::setStyle("Fusion");
    PipelineOverview overview;
    overview.setWindowTitle(QStringLiteral("水介质测试系统 - 实际管路总览"));
    overview.resize(1600, 1000);
    overview.showMaximized();
    return app.exec();
}
