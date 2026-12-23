#include "gui/PipelineOverview.h"
#include <QLineEdit>
#include "gui/OverviewWorker.h"
#include "OverviewData.h"
#include "ConfigManager.h"
#include <QByteArray>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QCoreApplication>
#include <QGraphicsObject>
#include <QGraphicsLineItem>
#include <QGraphicsScene>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStyle>
#include <QSvgRenderer>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QTableWidget>
#include <QTabWidget>
#include <QJsonArray>
#include <QJsonObject>
#include <QHeaderView>
#include <QRegularExpression>
#include <functional>
#include <map>
#include <set>

namespace WaterTest
{

    namespace
    {
        QString t1PressureStatus(const unsigned char *raw, bool showOpening = true)
        {
            switch (raw[382])
            {
            case 1:
                return QStringLiteral("T1 PID待机");
            case 2:
                return QStringLiteral("T1 PID调节中");
            case 3:
            {
                if (!showOpening)
                    return QStringLiteral("T1 PID已锁定");
                const float opening = overviewReal(raw + 240);
                if (raw[248] && std::isfinite(opening) && opening >= 0 && opening <= 100)
                    return QStringLiteral("T1 已锁定：保持 %1%").arg(opening, 0, 'f', 1);
                return QStringLiteral("T1 已锁定：给定无效");
            }
            default:
                return QStringLiteral("T1 PID状态未提供");
            }
        }

        QString engineeringStatus(quint8 errorCode)
        {
            switch (errorCode)
            {
            case 0:
                return QStringLiteral("正常");
            case 2:
                return QStringLiteral("无有效采样");
            case 3:
                return QStringLiteral("数据超时");
            case 4:
                return QStringLiteral("寄存器长度错误");
            case 5:
                return QStringLiteral("数据格式错误");
            case 6:
                return QStringLiteral("单位不支持");
            case 7:
                return QStringLiteral("仪表报警");
            default:
                return QStringLiteral("未知错误码 %1").arg(errorCode);
            }
        }

        struct ProductRecipe
        {
            QString line;
            QString model;
            std::array<double, 4> values{};
            std::array<QString, 5> measure{};
        };

        using RecipeKey = std::pair<QString, QString>;

        std::map<RecipeKey, ProductRecipe> loadTestRecipes(const QString &path)
        {
            QStringList candidates;
            const QFileInfo configured(path);
            if (configured.isAbsolute())
                candidates.push_back(configured.absoluteFilePath());
            else
            {
                const QString appDirectory = QCoreApplication::applicationDirPath();
                candidates << QDir::current().filePath(path)
                           << QDir(appDirectory).filePath(path)
                           << QDir(appDirectory).filePath(QStringLiteral("../../../%1").arg(path));
            }

            QFile file;
            for (const QString &candidate : candidates)
            {
                file.setFileName(QDir::cleanPath(candidate));
                if (file.open(QIODevice::ReadOnly))
                    break;
            }
            if (!file.isOpen())
                return {};

            QByteArray contents = file.readAll();
            if (contents.startsWith("\xEF\xBB\xBF"))
                contents.remove(0, 3);
            const QStringList lines = QString::fromUtf8(contents).split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
            if (lines.isEmpty())
                return {};
            QString header = lines.front().trimmed();
            const auto measureColumns = QStringLiteral(",proof_ms,proof_drop_max,high_leak_ms,low_leak_ms,low_limit");
            const bool hasMeasure = header.endsWith(measureColumns);
            if (hasMeasure)
                header.chop(measureColumns.size());
            const bool explicitLine = header.startsWith(QStringLiteral("line,"));
            if (explicitLine)
                header.remove(0, 5);
            const auto legacyHoldColumn = QStringLiteral(",hold_pressure,");
            const bool hasLegacyHold = header.contains(legacyHoldColumn);
            header.replace(legacyHoldColumn, QStringLiteral(","));
            if (header != QStringLiteral("model,high_pressure,low_pressure,high_limit") &&
                header != QStringLiteral("model,high_pressure,low_pressure,leak_limit"))
                return {};

            std::map<RecipeKey, ProductRecipe> recipes;
            std::set<RecipeKey> duplicates;
            for (int line = 1; line < lines.size(); ++line)
            {
                const QStringList fields = lines[line].split(QLatin1Char(','), Qt::KeepEmptyParts);
                const int baseColumns = 4 + (explicitLine ? 1 : 0) + (hasLegacyHold ? 1 : 0);
                if (fields.size() != baseColumns + (hasMeasure ? 5 : 0))
                    continue;
                const int modelIndex = explicitLine ? 1 : 0;
                const QString model = fields[modelIndex].trimmed();
                if (model.isEmpty())
                    continue;
                QString recipeLine = explicitLine ? fields[0].trimmed().toUpper() : QString();
                if (!explicitLine)
                    for (const QString &candidate : {QStringLiteral("DN100"), QStringLiteral("DN50"), QStringLiteral("DN25")})
                        if (model.startsWith(candidate, Qt::CaseInsensitive))
                        {
                            recipeLine = candidate;
                            break;
                        }
                if (recipeLine != QStringLiteral("DN25") && recipeLine != QStringLiteral("DN50") && recipeLine != QStringLiteral("DN100"))
                    continue;
                ProductRecipe recipe;
                recipe.line = recipeLine;
                recipe.model = model;
                for (int index = 0; index < 4; ++index)
                {
                    if (index == 2)
                        continue;
                    bool ok = false;
                    const int column = index == 3 ? baseColumns - 1 : modelIndex + 1 + index;
                    recipe.values[index] = fields[column].trimmed().toDouble(&ok);
                    if (!ok)
                        recipe.values[index] = index == 3 ? -1.0 : 0.0;
                }
                if (hasMeasure)
                    for (int index = 0; index < 5; ++index)
                        recipe.measure[index] = fields[baseColumns + index].trimmed();
                const RecipeKey key{recipeLine, model};
                if (duplicates.count(key) || recipes.count(key))
                {
                    recipes.erase(key);
                    duplicates.insert(key);
                    continue;
                }
                recipes.emplace(key, recipe);
            }
            return recipes;
        }
    }

    class OverviewItem : public QGraphicsObject
    {
    public:
        OverviewDevice device;
        QString reading = QStringLiteral("--");
        QString detail;
        QString lastSensorReading;
        QElapsedTimer lastSensorValid;
        QColor color = QColor("#6b7880");
        bool selected = false;
        bool moving = false;
        bool pumpSymbolRunning = false;
        int motionPhase = 0;
        std::unique_ptr<QSvgRenderer> symbol;
        std::function<void()> activated;

        QString displayName() const
        {
            switch (device.kind)
            {
            case OverviewKind::BallValve:
                return QStringLiteral("阀%1").arg(device.number);
            case OverviewKind::Pressure:
                return QStringLiteral("压感%1").arg(device.number);
            case OverviewKind::Temperature:
                return QStringLiteral("温感%1").arg(device.number);
            case OverviewKind::Flow:
                return QStringLiteral("流量计%1").arg(device.number);
            case OverviewKind::Bench:
                return QStringLiteral("夹装台 %1").arg(QString::fromStdString(device.label));
            case OverviewKind::AirValve:
                return QStringLiteral("气路电磁阀%1").arg(device.number);
            default:
                break;
            }
            return QString::fromStdString(device.label);
        }

        explicit OverviewItem(const OverviewDevice &value) : device(value)
        {
            QString asset;
            switch (device.kind)
            {
            case OverviewKind::BallValve:
            case OverviewKind::AirValve:
                asset = ":/hmi/valve-close.svg";
                break;
            case OverviewKind::Regulator:
                asset = ":/hmi/regulating-valve-close.svg";
                break;
            case OverviewKind::Flow:
                asset = ":/hmi/flowmeter.svg";
                break;
            case OverviewKind::Pump:
                asset = ":/hmi/pump-close.svg";
                break;
            case OverviewKind::Tank:
                asset = ":/hmi/tank.svg";
                break;
            default:
                break;
            }
            if (!asset.isEmpty())
                symbol = std::make_unique<QSvgRenderer>(asset);
            setData(0, QString::fromStdString(device.key));
            setToolTip(displayName());
        }
        QRectF boundingRect() const override
        {
            return device.kind == OverviewKind::Pump ? QRectF{-60, -76, 120, 174}
                                                     : QRectF{-46, -76, 92, 150};
        }
        void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override
        {
            painter->setRenderHint(QPainter::Antialiasing);
            if (selected)
            {
                painter->setPen(QPen(QColor("#147d92"), 2));
                painter->setBrush(QColor("#e6f4f4"));
                painter->drawRoundedRect(boundingRect().adjusted(1, 1, -1, -1), 4, 4);
            }
            painter->setPen(QColor("#233c42"));
            const auto itemRect = boundingRect();
            const auto drawLabel = [painter](const QRectF &rect, const QString &text, int pointSize)
            {
                QFont font("Microsoft YaHei UI", pointSize, QFont::DemiBold);
                painter->setFont(font);
                while (font.pointSize() > 1 && painter->fontMetrics().horizontalAdvance(text) > rect.width())
                {
                    font.setPointSize(font.pointSize() - 1);
                    painter->setFont(font);
                }
                painter->drawText(rect, Qt::AlignCenter, text);
            };
            drawLabel(QRectF(itemRect.left(), -75, itemRect.width(), 30), displayName(), 13);
            if (symbol && symbol->isValid())
            {
                painter->save();
                painter->setOpacity(color == QColor("#6b7880") ? 0.4 : 0.9);
                symbol->render(painter, QRectF(-32, -40, 64, 46));
                painter->restore();
            }
            else
            {
                painter->setBrush(QColor("#f5f8f8"));
                painter->setPen(QPen(color, 2));
                if (device.kind == OverviewKind::Bench)
                    painter->drawRect(QRectF(-34, -35, 68, 34));
                else
                    painter->drawEllipse(QRectF(-22, -43, 44, 44));
                painter->drawText(QRectF(-32, -40, 64, 36), Qt::AlignCenter,
                                  device.kind == OverviewKind::Pressure ? "P" : device.kind == OverviewKind::Temperature ? "T"
                                                                                                                         : QStringLiteral("夹装台"));
            }
            painter->setPen(color);
            if (moving)
            {
                painter->setBrush(Qt::NoBrush);
                painter->setPen(QPen(QColor("#d58619"), 4, Qt::SolidLine, Qt::RoundCap));
                painter->drawArc(QRectF(-36, -44, 72, 54), motionPhase * 16, 110 * 16);
            }
            painter->setPen(color);
            drawLabel(QRectF(itemRect.left(), 10, itemRect.width(), 28), reading, device.kind == OverviewKind::Pump ? 11 : 13);
            if (device.kind == OverviewKind::Pump && device.number == 2 && detail.startsWith(QStringLiteral("T1 PID")))
            {
                drawLabel(QRectF(itemRect.left(), 39, itemRect.width(), 28), detail, 13);
                return;
            }
            painter->setFont(QFont("Microsoft YaHei UI", device.kind == OverviewKind::Pump ? 9 : 10));
            painter->drawText(QRectF(itemRect.left(), 39, itemRect.width(), device.kind == OverviewKind::Pump ? 48 : 34), Qt::AlignHCenter | Qt::TextWordWrap, detail);
        }
        void mousePressEvent(QGraphicsSceneMouseEvent *event) override
        {
            if (event->button() == Qt::LeftButton && activated)
                activated();
            QGraphicsObject::mousePressEvent(event);
        }
    };

    class OverviewView : public QGraphicsView
    {
    public:
        QRectF focusRect;
        bool fit = true;
        explicit OverviewView(QGraphicsScene *scene) : QGraphicsView(scene) {}
        void fitScene()
        {
            if (!fit)
                return;
            fitInView(focusRect, Qt::KeepAspectRatio);
            centerOn(focusRect.center());
            verticalScrollBar()->setValue(verticalScrollBar()->minimum());
            horizontalScrollBar()->setValue(horizontalScrollBar()->minimum());
        }

    protected:
        void resizeEvent(QResizeEvent *event) override
        {
            QGraphicsView::resizeEvent(event);
            fitScene();
        }
    };

    struct PipelineOverview::Impl
    {
        PipelineOverview *owner;
        QThread thread;
        OverviewWorker *worker;
        OverviewView *view;
        QGraphicsScene *scene;
        std::map<std::string, OverviewItem *> items;
        std::map<int, QGraphicsLineItem *> branchFlowLines;
        std::array<QGraphicsLineItem *, 2> pumpFlowLines{};
        QGraphicsLineItem *sharedPumpLine = nullptr;
        std::array<QGraphicsLineItem *, 3> commonFlowLines{};
        OverviewItem *selected = nullptr;
        QLabel *selection;
        QLabel *feedback;
        QLabel *permission;
        QLabel *result;
        QLabel *updated;
        QLabel *plcStatus;
        QDoubleSpinBox *setpoint;
        QLabel *frequencyTargetLabel;
        QLabel *pressureTargetLabel;
        QDoubleSpinBox *pressureTarget;
        QComboBox *dn25Model = nullptr;
        QComboBox *recipeLine = nullptr;
        std::array<QDoubleSpinBox *, 3> dn25Draft{};
        std::array<QLineEdit *, 5> measureDraft{};
        QLabel *dn25RecipeStatus = nullptr;
        QPushButton *dn25Submit;
        QLabel *dn25Staged;
        QLabel *pumpFeedback = nullptr;
        QPushButton *testLargePump = nullptr;
        QPushButton *testSmallPump = nullptr;
        QPushButton *testStopPump = nullptr;
        QComboBox *lifetimeLine = nullptr;
        QComboBox *lifetimeRecipe = nullptr;
        QDoubleSpinBox *lifetimeHighPressure = nullptr;
        std::array<QDoubleSpinBox *, 4> lifetimeSettings{};
        QPushButton *lifetimeSubmit = nullptr;
        QPushButton *lifetimeStop = nullptr;
        QPushButton *lifetimeLargePump = nullptr;
        QPushButton *lifetimeSmallPump = nullptr;
        QPushButton *lifetimeStopPump = nullptr;
        QLabel *lifetimePumpFeedback = nullptr;
        QLabel *lifetimeCount = nullptr;
        QLabel *lifetimeStatus = nullptr;

        int selectedLifetimeDevice() const
        {
            const auto line = lifetimeLine->currentData().toString();
            return line == QStringLiteral("DN25") ? 25 : line == QStringLiteral("DN50") ? 50
                                                     : line == QStringLiteral("DN100")  ? 100
                                                                                        : 0;
        }
        std::map<RecipeKey, ProductRecipe> dn25Recipes;
        bool dn25RecipeAvailable = false;
        QComboBox *autoTestRuns;
        QComboBox *recordLine = nullptr;
        QComboBox *recordModel = nullptr;
        QTableWidget *autoTestStages;
        QLabel *autoTestSummary;
        QPushButton *pressureControl;
        QPushButton *open;
        QPushButton *close;
        QPushButton *stop;
        QPushButton *reset;
        QPushButton *apply;
        QByteArray data;
        bool ready = false;
        bool requestUncertain = false;
        QString localRequestState;
        bool snapshotDeferred = false;
        QElapsedTimer received;
        bool pumpAutoDraft = true;
        bool lastPumpAutomatic = false;
        bool pressureDraftEdited = false;

        explicit Impl(PipelineOverview *widget) : owner(widget), worker(new OverviewWorker) {}
        DN25Targets draftTargets() const
        {
            return {dn25Draft[0]->value(), dn25Draft[1]->value(), 0.0, dn25Draft[2]->value()};
        }
        bool draftMeasure(OverviewMeasureSettings &measure) const
        {
            std::array<bool, 5> parsed{};
            measure = {measureDraft[0]->text().toUInt(&parsed[0]), measureDraft[1]->text().toFloat(&parsed[1]),
                       measureDraft[2]->text().toUInt(&parsed[2]), measureDraft[3]->text().toUInt(&parsed[3]),
                       measureDraft[4]->text().toFloat(&parsed[4])};
            return std::all_of(parsed.begin(), parsed.end(), [](bool valid)
                               { return valid; }) &&
                   measure.proofMs > 0 && measure.highLeakMs > 0 && measure.lowLeakMs > 0 &&
                   std::isfinite(measure.proofDropMax) && measure.proofDropMax >= 0 &&
                   std::isfinite(measure.lowLimit) && measure.lowLimit >= 0;
        }
        ~Impl()
        {
            QMetaObject::invokeMethod(worker, [this]
                                      { worker->disconnectPlc(); }, Qt::BlockingQueuedConnection);
            thread.quit();
            thread.wait();
        }

        void add(const OverviewDevice &device, double horizontal, double vertical, int filterGroup = 1)
        {
            auto *item = new OverviewItem(device);
            item->setData(1, filterGroup);
            scene->addItem(item);
            item->setPos(horizontal, vertical);
            item->activated = [this, item]
            {
                if (selected)
                {
                    selected->selected = false;
                    selected->update();
                }
                selected = item;
                item->selected = true;
                item->update();
                if (item->device.kind == OverviewKind::Pump)
                {
                    setpoint->setRange(0.0, 50.0);
                    setpoint->setDecimals(1);
                    setpoint->setSuffix(QStringLiteral(" Hz"));
                    const auto *raw = reinterpret_cast<const unsigned char *>(data.constData());
                    const float value = data.size() == OverviewBufferSize
                                            ? overviewReal(raw + 354 + (item->device.number - 1) * 4)
                                            : 0.0f;
                    setpoint->setValue(std::isfinite(value) ? std::clamp<double>(value, 0.0, 50.0) : 0.0);
                }
                else
                {
                    setpoint->setRange(0.0, 100.0);
                    setpoint->setDecimals(1);
                    setpoint->setSuffix(QStringLiteral(" %"));
                    setpoint->setValue(0);
                }
                if (item->device.kind == OverviewKind::Regulator && data.size() == OverviewBufferSize)
                {
                    const auto *raw = reinterpret_cast<const unsigned char *>(data.constData());
                    const int offset = 240 + (item->device.number - 1) * 12;
                    const float value = overviewReal(raw + offset);
                    if (raw[offset + 8] && std::isfinite(value))
                        setpoint->setValue(value);
                }
                refreshControls();
            };
            items.emplace(device.key, item);
        }

        QGraphicsLineItem *line(double startX, double startY, double endX, double endY, int filterGroup = 1)
        {
            auto *pipe = scene->addLine(startX, startY, endX, endY, QPen(QColor("#8cb9c2"), 6, Qt::SolidLine, Qt::RoundCap));
            pipe->setData(1, filterGroup);
            pipe->setZValue(-1);
            return pipe;
        }

        static QColor flowColor(OverviewFlowState state)
        {
            switch (state)
            {
            case OverviewFlowState::PathReady:
                return QColor("#247b9b");
            case OverviewFlowState::Flowing:
                return QColor("#16845b");
            case OverviewFlowState::Stopped:
                return QColor("#84939a");
            case OverviewFlowState::Fault:
                return QColor("#c43e36");
            case OverviewFlowState::Unknown:
                return QColor("#aab5ba");
            }
            return QColor("#aab5ba");
        }

        static void setPipeState(QGraphicsLineItem *pipe, OverviewFlowState state, int phase)
        {
            if (!pipe)
                return;
            QPen pen(flowColor(state), 6, state == OverviewFlowState::Flowing ? Qt::DashLine : Qt::SolidLine, Qt::RoundCap);
            if (state == OverviewFlowState::Flowing)
            {
                pen.setDashPattern({3.0, 2.0});
                pen.setDashOffset(phase % 20);
            }
            pipe->setPen(pen);
        }

        OverviewFlowState branchState(const unsigned char *raw, int flowMeter, const int *valves, int valveCount, bool pumpRunning) const
        {
            std::array<uint8_t, 4> states{};
            std::array<uint8_t, 4> faults{};
            if (valveCount > static_cast<int>(states.size()))
                return OverviewFlowState::Unknown;
            for (int index = 0; index < valveCount; ++index)
            {
                const int offset = 208 + (valves[index] - 1) * 2;
                states[index] = raw[offset];
                faults[index] = raw[offset + 1];
            }
            const int sensorIndex = 21 + flowMeter - 25;
            const int sensorOffset = 16 + sensorIndex * 8;
            const auto measuredState = overviewBranchFlowState(raw[sensorOffset + 4] != 0,
                                                               raw[sensorOffset + 5], overviewReal(raw + sensorOffset), states.data(), faults.data(), valveCount);
            if (pumpRunning && raw[sensorOffset + 5] != 7 &&
                (measuredState == OverviewFlowState::Unknown || measuredState == OverviewFlowState::Stopped))
            {
                bool valvesOpen = true;
                for (int index = 0; index < valveCount; ++index)
                    valvesOpen = valvesOpen && states[index] == 3 && faults[index] == 0;
                if (valvesOpen)
                    return OverviewFlowState::PathReady;
            }
            return measuredState;
        }

        void updatePipeStates(const unsigned char *raw, bool snapshotValid, int phase)
        {
            if (!snapshotValid)
            {
                for (auto *pipe : pumpFlowLines)
                    setPipeState(pipe, OverviewFlowState::Unknown, phase);
                setPipeState(sharedPumpLine, OverviewFlowState::Unknown, phase);
                for (const auto &entry : branchFlowLines)
                    setPipeState(entry.second, OverviewFlowState::Unknown, phase);
                for (auto *pipe : commonFlowLines)
                    setPipeState(pipe, OverviewFlowState::Unknown, phase);
                return;
            }
            std::array<OverviewFlowState, 2> pumpStates{};
            for (int index = 0; index < 2; ++index)
            {
                const int statusByte = 352 + index;
                const bool running = (raw[statusByte] & 0x01) != 0;
                const bool statusValid = (raw[383] & (1u << index)) != 0;
                const auto displayState = !statusValid ? OverviewFlowState::Unknown
                                          : running    ? OverviewFlowState::PathReady
                                                       : OverviewFlowState::Stopped;
                pumpStates[index] = displayState;
                setPipeState(pumpFlowLines[index], displayState, phase);
            }
            const int dn100Valves[] = {12, 13, 14, 15};
            const int dn50Valves[] = {9, 10, 11};
            const int dn25Valves[] = {6, 7, 8};
            const bool pumpRunning = pumpStates[0] == OverviewFlowState::PathReady ||
                                     pumpStates[1] == OverviewFlowState::PathReady;
            const OverviewFlowState branchStates[] = {
                branchState(raw, 27, dn100Valves, 4, pumpRunning),
                branchState(raw, 26, dn50Valves, 3, pumpRunning),
                branchState(raw, 25, dn25Valves, 3, pumpRunning)};
            setPipeState(branchFlowLines[100], branchStates[0], phase);
            setPipeState(branchFlowLines[50], branchStates[1], phase);
            setPipeState(branchFlowLines[25], branchStates[2], phase);
            const auto commonState = overviewSharedFlowState(
                pumpStates.data(), static_cast<int>(pumpStates.size()), branchStates, 3);
            for (auto *pipe : commonFlowLines)
                setPipeState(pipe, commonState, phase);
            setPipeState(sharedPumpLine, commonState, phase);
        }

        void title(const QString &text, double horizontal, double vertical, int filterGroup = 1)
        {
            auto *label = scene->addText(text, QFont("Microsoft YaHei UI", 16, QFont::DemiBold));
            label->setDefaultTextColor(QColor("#284c52"));
            label->setData(1, filterGroup);
            label->setPos(horizontal, vertical);
        }

        void draw()
        {
            scene->setBackgroundBrush(QColor("#f5f8f8"));
            add({"S4", "S4", OverviewKind::BallValve, 4}, 420, 110);
            add({"P2", "P2", OverviewKind::Pressure, 2}, 520, 110);
            add({"S3", "S3", OverviewKind::BallValve, 3}, 620, 110);
            add({"Pump2", "大泵", OverviewKind::Pump, 2}, 740, 110);

            add({"S2", "S2", OverviewKind::BallValve, 2}, 310, 270);
            add({"P1", "P1", OverviewKind::Pressure, 1}, 830, 270);
            add({"S1", "S1", OverviewKind::BallValve, 1}, 950, 270);
            add({"Pump1", "小泵", OverviewKind::Pump, 1}, 1140, 270);

            pumpFlowLines[1] = line(60, 110, 790, 110);
            pumpFlowLines[0] = line(60, 270, 1190, 270);
            sharedPumpLine = line(60, 110, 60, 900);
            title(QStringLiteral("←"), 100, 72);
            title(QStringLiteral("←"), 100, 232);
            add({"P3", "P3", OverviewKind::Pressure, 3}, 170, 900);
            add({"S5", "S5", OverviewKind::BallValve, 5}, 325, 900);
            add({"T1", "T1", OverviewKind::Regulator, 1}, 485, 900);
            commonFlowLines[0] = line(60, 900, 250, 900);
            commonFlowLines[1] = line(250, 900, 400, 900);
            commonFlowLines[2] = line(400, 900, 570, 900);
            title(QStringLiteral("→"), 574, 912);
            const std::array<int, 3> rowBranches = {2, 1, 0};
            for (int row = 0; row < 3; ++row)
            {
                const int branch = rowBranches[row];
                const double vertical = 420 + row * 160;
                const int filterGroup = branch + 2;
                title(QString("DN%1").arg(std::array<int, 3>{25, 50, 100}[branch]), 80, vertical - 65, filterGroup);
                const auto devices = overviewBranch(branch);
                branchFlowLines[std::array<int, 3>{25, 50, 100}[branch]] = line(60, vertical, 1660, vertical, filterGroup);
                for (std::size_t index = 0; index < devices.size(); ++index)
                    add(devices[index], 180 + index * 104, vertical, filterGroup);
                auto *junction = scene->addEllipse(52, vertical - 8, 16, 16,
                                                   QPen(QColor("#4d8995"), 2), QBrush(QColor("#d9ecee")));
                junction->setData(1, filterGroup);
                junction->setZValue(1);
                title(QStringLiteral("→"), 1594, vertical + 12, filterGroup);
            }
            scene->setSceneRect(0, 0, 1640, 1040);
        }

        void updateImage(const QByteArray &bytes, bool commandReady)
        {
            data = bytes;
            ready = commandReady;
            if (data.size() == OverviewBufferSize)
                lastPumpAutomatic = data[371] != 0;
            if (!data.isEmpty())
                received.restart();
            updated->setText(data.isEmpty() ? QStringLiteral("数据无效") : QDateTime::currentDateTime().toString("HH:mm:ss"));
            const auto *raw = reinterpret_cast<const unsigned char *>(data.constData());
            for (auto &entry : items)
            {
                auto *item = entry.second;
                const auto &device = item->device;
                if (data.size() != OverviewBufferSize)
                {
                    item->lastSensorReading.clear();
                    item->lastSensorValid.invalidate();
                }
                item->reading = "--";
                item->color = QColor("#6b7880");
                item->detail = QStringLiteral("状态未知");
                item->moving = false;
                if (device.kind == OverviewKind::Tank || device.kind == OverviewKind::Bench)
                {
                    item->reading.clear();
                    item->detail.clear();
                }
                else if (data.size() == OverviewBufferSize)
                {
                    if (device.kind == OverviewKind::Pump)
                    {
                        const int pumpIndex = device.number - 1;
                        const bool statusValid = (raw[383] & (1u << pumpIndex)) != 0;
                        const bool running = (raw[352 + pumpIndex] & 0x01u) != 0;
                        const bool largePump = device.number == 2;
                        const bool controlMapped = (raw[362] & (1u << pumpIndex)) != 0;
                        if (largePump)
                            item->detail = lastPumpAutomatic ? t1PressureStatus(raw, false) : QStringLiteral("手动频率");
                        if (statusValid)
                        {
                            item->reading = running ? QStringLiteral("运行") : QStringLiteral("停止");
                            item->color = running ? QColor("#176292") : QColor("#58656c");
                            if (largePump && running && lastPumpAutomatic)
                            {
                                if (raw[382] == 2)
                                    item->color = QColor("#a04e00");
                                else if (raw[382] == 3)
                                    item->color = QColor("#16794e");
                            }
                            if (!largePump)
                                item->detail = !controlMapped ? QStringLiteral("I0.0反馈 | 泵控制映射未确认")
                                               : running      ? QStringLiteral("I0.0反馈 | 手动运行")
                                                              : QStringLiteral("I0.0反馈 | 手动停止");
                            if (item->symbol && item->pumpSymbolRunning != running &&
                                item->symbol->load(running ? QStringLiteral(":/hmi/pump-open.svg") : QStringLiteral(":/hmi/pump-close.svg")))
                                item->pumpSymbolRunning = running;
                        }
                        else if (largePump)
                            item->reading = QStringLiteral("反馈无效");
                        else
                            item->detail = QStringLiteral("I0.0运行反馈无效");
                    }
                    else if (device.kind == OverviewKind::BallValve)
                    {
                        const int offset = 208 + (device.number - 1) * 2;
                        item->moving = raw[336 + device.number - 1] != 0 && raw[offset] != 0 &&
                                       raw[offset] != 4 && raw[offset + 1] == 0;
                        static const QStringList states = {QStringLiteral("无效"), QStringLiteral("未到位"), QStringLiteral("已关闭"), QStringLiteral("已打开"), QStringLiteral("限位冲突")};
                        item->reading = raw[offset] < states.size() ? states[raw[offset]] : QStringLiteral("未知状态");
                        item->detail = raw[offset + 1] ? QString("故障 %1").arg(raw[offset + 1]) : raw[336 + device.number - 1] ? QStringLiteral("动作中")
                                                                                                                                : QStringLiteral("待命");
                        if (raw[offset] == 4 || raw[offset + 1])
                            item->color = QColor("#ba3d36");
                        else if (raw[offset])
                            item->color = raw[offset] == 3 ? QColor("#16794e") : QColor("#426471");
                        item->symbol->load(raw[offset] == 3 ? QStringLiteral(":/hmi/valve-open.svg") : QStringLiteral(":/hmi/valve-close.svg"));
                    }
                    else if (device.kind == OverviewKind::AirValve)
                    {
                        const quint8 state = raw[363 + device.number - 1];
                        item->reading = state ? QStringLiteral("已打开") : QStringLiteral("已关闭");
                        item->detail = QStringLiteral("SR40 Q16.%1").arg(device.number + 1);
                        item->color = state ? QColor("#16794e") : QColor("#426471");
                        item->symbol->load(state ? QStringLiteral(":/hmi/valve-open.svg") : QStringLiteral(":/hmi/valve-close.svg"));
                    }
                    else if (device.kind == OverviewKind::Regulator)
                    {
                        const int offset = 240 + (device.number - 1) * 12;
                        const float position = overviewReal(raw + offset + 4);
                        const float command = overviewReal(raw + offset);
                        if (raw[offset + 9] && std::isfinite(position))
                        {
                            item->reading = QStringLiteral("实际 %1%").arg(position, 0, 'f', 1);
                            item->color = QColor("#16794e");
                        }
                        else
                        {
                            item->reading = QStringLiteral("反馈无效");
                            item->color = QColor("#ba3d36");
                        }
                        item->detail = raw[offset + 8] && std::isfinite(command)
                                           ? QStringLiteral("设定 %1%").arg(command, 0, 'f', 1)
                                           : QStringLiteral("设定无效");
                    }
                    else
                    {
                        const int index = device.kind == OverviewKind::Pressure ? device.number - 1 : device.kind == OverviewKind::Temperature ? 18 + device.number - 21
                                                                                                                                               : 21 + device.number - 25;
                        const int offset = 16 + index * 8;
                        const float value = overviewReal(raw + offset);
                        const QString unit = device.kind == OverviewKind::Pressure ? "kgf/cm²" : device.kind == OverviewKind::Temperature ? "°C"
                                                                                                                                          : "m³/h";
                        item->detail = unit + QStringLiteral(" / ") + engineeringStatus(raw[offset + 5]);
                        if (raw[offset + 4] && std::isfinite(value))
                        {
                            item->reading = QString::number(value, 'f', device.kind == OverviewKind::Temperature ? 1 : 3);
                            item->color = QColor("#146b7d");
                            item->lastSensorReading = item->reading;
                            item->lastSensorValid.restart();
                        }
                        else if (!raw[offset + 4] && raw[offset + 5] == 2 &&
                                 item->lastSensorValid.isValid() && item->lastSensorValid.elapsed() < 5000)
                        {
                            item->reading = item->lastSensorReading;
                            item->detail = unit + QStringLiteral(" / 上次数值，采集无效");
                        }
                        else
                        {
                            item->lastSensorReading.clear();
                            item->lastSensorValid.invalidate();
                        }
                    }
                }
                item->update();
            }
            updatePipeStates(raw, data.size() == OverviewBufferSize, 0);
            refreshControls();
        }

        void refreshControls()
        {
            const auto *image = reinterpret_cast<const unsigned char *>(data.constData());
            const bool fresh = data.size() == OverviewBufferSize && received.isValid() && received.elapsed() < 2000;
            const QString selectedLine = recipeLine->currentData().toString();
            const int selectedDevice = selectedLine.mid(2).toInt();
            const bool supported = fresh && overviewTargetsAvailable(image, selectedDevice);
            const DN25Targets targets = draftTargets();
            const QString selectedModel = dn25Model->currentData().toString();
            const bool recipeValid = dn25RecipeAvailable && !selectedModel.isEmpty() && selectedDevice != 0 &&
                                     overviewTargetsValid(selectedDevice, targets);
            const int versionOffset = overviewRecipeVersionOffset(selectedDevice);
            const DN25Targets staged = supported ? overviewRecipeValues(image, selectedDevice) : DN25Targets{};
            OverviewMeasureSettings measure{};
            const bool requestAvailable = fresh && !requestUncertain;
            const bool measureValid = draftMeasure(measure);
            const bool canSubmit = requestAvailable && supported && recipeValid && measureValid;
            const bool stagedHigh = supported && overviewUInt(image + versionOffset, 4) != 0 &&
                                    std::abs(staged[0] - targets[0]) <= 0.001;
            testLargePump->setEnabled(requestAvailable && recipeValid && stagedHigh);
            testSmallPump->setEnabled(requestAvailable && recipeValid && stagedHigh);
            testStopPump->setEnabled(requestAvailable);
            dn25Submit->setEnabled(canSubmit);
            dn25Submit->setProperty("commandAllowed", canSubmit);
            QString stagedStatus = !fresh                                    ? QStringLiteral("暂存状态未知")
                                   : !supported                              ? QStringLiteral("PLC 不支持 %1 配方接口").arg(selectedLine)
                                   : !overviewUInt(image + versionOffset, 4) ? QStringLiteral("PLC 尚未暂存")
                                                                             : QStringLiteral("PLC 已暂存 v%1：高 %2 / 低 %3 / 泄漏 %4")
                                                                                   .arg(overviewUInt(image + versionOffset, 4))
                                                                                   .arg(staged[0])
                                                                                   .arg(staged[1])
                                                                                   .arg(staged[3]);
            if (supported && overviewUInt(image + versionOffset, 4) != 0 && image[371])
                stagedStatus += QStringLiteral("\n新配方在下次测试启动时使用，不改变当前泵目标");
            if (!canSubmit)
            {
                QString reason;
                if (!fresh)
                    reason = QStringLiteral("PLC 数据未更新");
                else if (!supported)
                    reason = QStringLiteral("当前产线的配方接口不可用");
                else if (!recipeValid)
                    reason = QStringLiteral("未选择有效型号或测试参数无效");
                else if (requestUncertain)
                    reason = QStringLiteral("上次请求结果未知，需核对现场");
                else
                    reason = QStringLiteral("测量参数无效");
                stagedStatus += QStringLiteral("\n无法下发：%1").arg(reason);
            }
            dn25Staged->setText(stagedStatus);
            const auto pumpState = [fresh, image](int index)
            {
                if (!fresh || !(image[383] & (1u << index)))
                    return QStringLiteral("反馈无效");
                return (image[352 + index] & 1u) ? QStringLiteral("运行中") : QStringLiteral("停止");
            };
            QString pumpStatus = QStringLiteral("水泵反馈：小泵 %1 / 大泵 %2").arg(pumpState(0), pumpState(1));
            if (fresh)
            {
                pumpStatus += image[371] ? QStringLiteral(" / 压力自动") : QStringLiteral(" / 手动频率");
                if (image[371])
                {
                    const float pumpTarget = overviewReal(image + 372);
                    if (std::isfinite(pumpTarget))
                        pumpStatus += QStringLiteral(" / 当前泵目标 %1 kgf/cm²").arg(pumpTarget, 0, 'f', 2);
                    const auto pressureText = [image](int sensor)
                    {
                        const int offset = 16 + (sensor - 1) * 8;
                        const float pressure = overviewReal(image + offset);
                        return image[offset + 4] && std::isfinite(pressure)
                                   ? QString::number(pressure, 'f', 2)
                                   : QStringLiteral("无有效读数");
                    };
                    pumpStatus += QStringLiteral("\n实测（kgf/cm²）：P2 %1 / P3 %2").arg(pressureText(2), pressureText(3));
                    pumpStatus += QStringLiteral("\n") + t1PressureStatus(image);
                    pumpStatus += QStringLiteral("\n换线或更改建压目标：结束当前测试并停止建压后，按新配方重新建压");
                }
            }
            pumpFeedback->setText(pumpStatus);
            if (lifetimeLine && lifetimeHighPressure && lifetimeCount && lifetimeSubmit && lifetimeStatus)
            {
                const QString lifetimeLineName = lifetimeLine->currentData().toString();
                const int lifetimeDevice = selectedLifetimeDevice();
                const auto lifetimeState = fresh ? overviewLifetimeStatus(image, lifetimeDevice) : OverviewLifetimeStatus{};
                const bool lifetimeJobSupported = lifetimeState.available &&
                                                  overviewUInt(image + OverviewLifetimeStatusOffset, 4) == OverviewLifetimeJobCapability;
                const auto startedJob = lifetimeJobSupported ? overviewLifetimeJobId(image, lifetimeDevice) : 0;
                const bool lifetimeRecipeSelected = lifetimeRecipe->currentIndex() >= 0 &&
                                                    !lifetimeRecipe->currentData().toString().isEmpty();
                const double lifetimePressure = lifetimeHighPressure->value();
                const bool lifetimeValid = lifetimeRecipeSelected && std::isfinite(lifetimePressure) &&
                                           lifetimePressure >= 0.5 && lifetimePressure <= 25.0;
                const bool lifetimeStagedHigh = fresh && overviewTargetsAvailable(image, lifetimeDevice) &&
                                                overviewUInt(image + overviewRecipeVersionOffset(lifetimeDevice), 4) != 0 &&
                                                std::abs(overviewRecipeValues(image, lifetimeDevice)[0] - lifetimePressure) <= 0.001;
                const bool lifetimeCanBuild = requestAvailable && lifetimeValid && lifetimeStagedHigh;
                lifetimeLargePump->setEnabled(lifetimeCanBuild);
                lifetimeSmallPump->setEnabled(lifetimeCanBuild);
                lifetimeStopPump->setEnabled(requestAvailable);
                lifetimePumpFeedback->setText(pumpStatus);
                const bool lifetimeCanSubmit = requestAvailable && lifetimeJobSupported &&
                                               overviewTargetsAvailable(image, lifetimeDevice) && lifetimeValid;
                lifetimeSubmit->setEnabled(lifetimeCanSubmit);
                lifetimeSubmit->setProperty("commandAllowed", lifetimeCanSubmit);
                lifetimeStop->setEnabled(lifetimeState.available && requestAvailable &&
                                         lifetimeState.active);
                lifetimeCount->setText(!fresh                  ? QStringLiteral("累计开阀次数：未同步")
                                       : !lifetimeJobSupported ? QStringLiteral("累计开阀次数：作业接口不可用")
                                       : startedJob != 0
                                           ? QStringLiteral("%1 最近已启动作业 %2，累计开阀：%3 次")
                                                 .arg(lifetimeLineName)
                                                 .arg(startedJob)
                                                 .arg(lifetimeState.count)
                                           : QStringLiteral("%1 暂无已启动寿命作业").arg(lifetimeLineName));
                QString jobStatus;
                if (!fresh)
                    jobStatus = QStringLiteral("等待 PLC 数据");
                else if (!lifetimeState.available)
                    jobStatus = QStringLiteral("PLC 未接入寿命接口");
                else if (lifetimeState.active)
                    jobStatus = QStringLiteral("寿命测试运行中");
                else if (!lifetimeJobSupported)
                    jobStatus = QStringLiteral("PLC 未启用新版寿命作业接口");
                else if (!lifetimeState.countValid)
                    jobStatus = QStringLiteral("未下发寿命作业");
                else if (startedJob == 0)
                    jobStatus = QStringLiteral("作业已下发，尚无启动记录；从本线 HMI 启动");
                else
                    jobStatus = QStringLiteral("当前未运行，PLC 有作业下发记录");
                if (lifetimeJobSupported && lifetimeDevice == 100 && !lifetimeState.active)
                {
                    if (image[507] == 1)
                        jobStatus += QStringLiteral("\n上次启动未受理：需先下发配方和寿命作业");
                    else if (image[507] == 3)
                        jobStatus += QStringLiteral("\n上次启动未受理：PLC 不允许启动");
                }
                lifetimeStatus->setText(QStringLiteral("%1：%2").arg(lifetimeLineName, jobStatus));
            }
            if (!selected)
            {
                for (auto *button : {open, close, stop, reset, apply})
                    button->setEnabled(false);
                setpoint->setEnabled(false);
                return;
            }
            const auto &device = selected->device;
            const bool bench = device.kind == OverviewKind::Bench && overviewBenchStatusOffset(device.number) >= 0;
            const bool largePump = device.kind == OverviewKind::Pump && device.number == 2;
            pressureControl->setVisible(largePump);
            selection->setText(selected->displayName());
            feedback->setText(selected->reading + "\n" + selected->detail);
            const int group = overviewGroup(device.kind, device.number);
            const auto *raw = reinterpret_cast<const unsigned char *>(data.constData());
            const bool pump = device.kind == OverviewKind::Pump;
            const bool snapshotFresh = data.size() == OverviewBufferSize && received.isValid() &&
                                       received.elapsed() < 2000;
            const bool requestIdle = snapshotFresh && raw[405] == 0 && localRequestState.isEmpty() &&
                                     (overviewUInt(raw + 400, 4) == 0 ||
                                      overviewUInt(raw + 392, 4) == overviewUInt(raw + 400, 4));
            const bool benchAvailable = bench && snapshotFresh && overviewBenchInterfaceAvailable(raw, device.number);
            const bool available = group >= 0 && snapshotFresh && ready && requestIdle;
            const bool automatic = largePump && pumpAutoDraft;
            pressureControl->blockSignals(true);
            pressureControl->setChecked(automatic);
            pressureControl->blockSignals(false);
            pressureControl->setEnabled(largePump);
            const auto updateButtonText = [](QPushButton *button, const QString &text)
            {
                if (button->text() != text)
                    button->setText(text);
            };
            updateButtonText(pressureControl, automatic ? QStringLiteral("当前选择：压力自动") : QStringLiteral("当前选择：手动频率"));
            pressureTargetLabel->setVisible(largePump && automatic);
            pressureTarget->setVisible(largePump && automatic);
            frequencyTargetLabel->setVisible(largePump && !automatic);
            if (automatic && snapshotFresh && lastPumpAutomatic)
            {
                const float target = overviewReal(raw + 372);
                if (std::isfinite(target) && std::abs(target - pressureTarget->value()) < 0.0001)
                    pressureDraftEdited = false;
                if (!pressureDraftEdited && std::isfinite(target) && !pressureTarget->hasFocus())
                {
                    const QSignalBlocker blocker(pressureTarget);
                    pressureTarget->setValue(std::clamp<double>(target, 0.0, 25.0));
                }
            }
            if (bench)
                feedback->setText(benchAvailable ? (raw[overviewBenchStatusOffset(device.number)] ? QStringLiteral("输出命令：打开")
                                                                                                  : QStringLiteral("输出命令：关闭"))
                                                 : QStringLiteral("输出命令：未知"));
            setpoint->setEnabled(device.kind == OverviewKind::Regulator || pump);
            if (!snapshotFresh)
                permission->setText(QStringLiteral("PLC 快照无效或已超时，点击时重新读取 PLC 状态"));
            else if (bench && !benchAvailable)
                permission->setText(QStringLiteral("夹装台输出待接入"));
            else if (group < 0)
                permission->setText(QStringLiteral("只读设备"));
            else if (!localRequestState.isEmpty())
                permission->setText(localRequestState);
            else if (snapshotDeferred && available)
                permission->setText(QStringLiteral("PLC 正在同步，设备状态暂显上一帧"));
            else if (raw[405] != 0)
                permission->setText(QStringLiteral("PLC 桥接忙位为 %1，后续请求排队等待").arg(raw[405]));
            else if (!requestIdle)
                permission->setText(QStringLiteral("PLC 请求序号 %1 与确认序号 %2 不一致，后续请求排队等待")
                                        .arg(overviewUInt(raw + 392, 4))
                                        .arg(overviewUInt(raw + 400, 4)));
            else if (!ready)
                permission->setText(QStringLiteral("写入通道尚未就绪"));
            else
                permission->setText(QStringLiteral("PLC 请求通道就绪"));
            const bool ball = device.kind == OverviewKind::BallValve;
            const bool air = device.kind == OverviewKind::AirValve;
            open->setVisible(ball || air || pump || bench);
            close->setVisible(ball || air || pump || bench);
            updateButtonText(open, pump ? QStringLiteral("启动") : QStringLiteral("打开"));
            updateButtonText(close, pump ? QStringLiteral("停止") : QStringLiteral("关闭"));
            stop->setVisible(ball);
            reset->setVisible(ball);
            apply->setVisible(device.kind == OverviewKind::Regulator || pump);
            updateButtonText(apply, pump ? (largePump && automatic ? QStringLiteral("应用目标压力") : QStringLiteral("设定频率"))
                                         : QStringLiteral("应用开度"));
            setpoint->setVisible(device.kind == OverviewKind::Regulator || (pump && !(largePump && automatic)));
            const bool moving = available && ball && raw[336 + device.number - 1] != 0;
            open->setEnabled(ball || air || pump || bench);
            close->setEnabled(ball || air || pump || bench);
            reset->setEnabled(ball);
            stop->setEnabled(ball);
            apply->setEnabled(device.kind == OverviewKind::Regulator || pump);
            open->setProperty("commandAllowed", available && (ball ? !moving : air || pump || benchAvailable));
            close->setProperty("commandAllowed", open->property("commandAllowed"));
            reset->setProperty("commandAllowed", available && ball && !moving);
            stop->setProperty("commandAllowed", available && ball);
            apply->setProperty("commandAllowed", available && (device.kind == OverviewKind::Regulator || pump) &&
                                                     (!automatic || overviewCommandValid(8, 2, pressureTarget->value())));
        }

        void submit(int operation, double value)
        {
            if (!selected || !overviewCommandValid(operation, selected->device.number, value))
            {
                result->setText(QStringLiteral("未发送：设备或给定无效"));
                return;
            }
            const auto device = selected->device;
            result->setText(QStringLiteral("等待通信线程处理"));
            QMetaObject::invokeMethod(worker, [this, operation, device, value]
                                      { worker->submit(operation, device.number, value); }, Qt::QueuedConnection);
        }
    };

    PipelineOverview::PipelineOverview(QWidget *parent) : QWidget(parent), m_impl(std::make_unique<Impl>(this))
    {
        auto &impl = *m_impl;
        setObjectName("pipelineOverview");
        setMinimumSize(980, 650);
        setStyleSheet("#pipelineOverview { background: #f5f8f8; color: #233c42; }"
                      "#pipelineOverview QLabel { color: #233c42; background: transparent; }"
                      "#pipelineOverview QPushButton { min-height: 30px; border-radius: 4px; padding: 3px 9px; }"
                      "#pipelineOverview QDoubleSpinBox { min-height: 28px; }");
        auto *rootLayout = new QVBoxLayout(this);
        auto *tabs = new QTabWidget;
        rootLayout->addWidget(tabs);
        auto *overviewPage = new QWidget;
        auto *recordsPage = new QWidget;
        tabs->addTab(overviewPage, QStringLiteral("管路总览"));
        tabs->addTab(recordsPage, QStringLiteral("测试记录"));
        auto *layout = new QHBoxLayout(overviewPage);
        auto *leftPane = new QWidget;
        auto *leftLayout = new QVBoxLayout(leftPane);
        leftLayout->setContentsMargins(0, 0, 0, 0);
        auto *toolbar = new QHBoxLayout;
        auto *heading = new QLabel(QStringLiteral("实际管路总览"));
        heading->setFont(QFont("Microsoft YaHei UI", 16, QFont::DemiBold));
        toolbar->addWidget(heading);
        toolbar->addStretch();
        impl.updated = new QLabel(QStringLiteral("未采集"));
        toolbar->addWidget(impl.updated);
        leftLayout->addLayout(toolbar);
        impl.plcStatus = new QLabel(QStringLiteral("PLC 状态：等待连接"));
        impl.plcStatus->setObjectName("overviewPlcStatus");
        impl.plcStatus->setWordWrap(true);
        impl.plcStatus->setStyleSheet("QLabel#overviewPlcStatus { padding: 5px 8px; background: #e8eeee; color: #344b50; }");
        leftLayout->addWidget(impl.plcStatus);
        impl.scene = new QGraphicsScene(this);
        impl.view = new OverviewView(impl.scene);
        impl.view->setFrameShape(QFrame::NoFrame);
        impl.view->setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        impl.view->setDragMode(QGraphicsView::NoDrag);
        impl.draw();
        impl.view->focusRect = impl.scene->sceneRect();
        leftLayout->addWidget(impl.view, 1);
        layout->addWidget(leftPane, 1);
        auto *verticalDivider = new QFrame;
        verticalDivider->setObjectName("overviewVerticalDivider");
        verticalDivider->setFixedWidth(2);
        verticalDivider->setStyleSheet("background: #9aafb2;");
        layout->addWidget(verticalDivider);
        auto *rightPane = new QWidget;
        rightPane->setObjectName("overviewRightPane");
        rightPane->setMinimumWidth(360);
        rightPane->setMaximumWidth(440);
        auto *rightPaneLayout = new QVBoxLayout(rightPane);
        rightPaneLayout->setContentsMargins(0, 0, 0, 0);
        rightPaneLayout->setSpacing(0);
        auto *sidebar = new QWidget;
        sidebar->setObjectName("deviceSidebar");
        sidebar->setMinimumWidth(360);
        sidebar->setMaximumWidth(440);
        sidebar->setStyleSheet(
            "QPushButton { min-height: 42px; padding: 3px 12px; border: 1px solid #718a91; "
            "border-radius: 4px; background: #e7eff0; color: #233c42; font-size: 15px; font-weight: bold; }"
            "QPushButton:hover:enabled { border: 2px solid #173b45; }"
            "QPushButton:pressed { background: #b7cfd1; }"
            "QPushButton:disabled { background: #e5e9e9; color: #899798; border: 1px solid #cbd4d4; }"
            "QPushButton#deviceOpenButton:enabled, QPushButton#deviceApplyButton:enabled "
            "{ background: #187755; color: white; border-color: #126044; }"
            "QPushButton#deviceCloseButton:enabled { background: #b64b3d; color: white; border-color: #94392f; }"
            "QPushButton#deviceStopButton:enabled { background: #d9972f; color: #211b11; border-color: #ad7521; }"
            "QPushButton#confirmUncertainResult:enabled { background: #f1ce7c; color: #302614; border-color: #ad7521; }");
        auto *sidebarLayout = new QVBoxLayout(sidebar);
        sidebarLayout->setContentsMargins(0, 0, 0, 0);
        sidebarLayout->setSpacing(0);
        auto *deviceControls = new QWidget;
        deviceControls->setObjectName("overviewDeviceControls");
        deviceControls->setStyleSheet("QPushButton { min-height: 30px; padding: 2px 6px; font-size: 14px; }");
        auto *side = new QVBoxLayout(deviceControls);
        side->setContentsMargins(10, 2, 2, 2);
        side->setSpacing(2);
        auto &config = ConfigManager::getInstance();
        const QString plcAddress = QString::fromStdString(config.getString("plc.ip", "192.168.33.1"));
        const int bridgeDbNumber = config.getInt("overview.db_number", 0);
        const QString databasePath = QString::fromStdString(config.getString("overview.database_path", "data/system.db"));
        const QString recipePath = QString::fromStdString(config.getString("overview.recipe_path", "config/test_recipes.csv"));
        impl.dn25Recipes = loadTestRecipes(recipePath);
        impl.selection = new QLabel(QStringLiteral("设备详情"));
        impl.selection->setFont(QFont("Microsoft YaHei UI", 14, QFont::DemiBold));
        side->addWidget(impl.selection);
        impl.feedback = new QLabel("--");
        impl.feedback->setWordWrap(true);
        side->addWidget(impl.feedback);
        impl.permission = new QLabel(QStringLiteral("未选择设备"));
        impl.permission->setObjectName("devicePermission");
        impl.permission->setWordWrap(true);
        side->addWidget(impl.permission);
        impl.setpoint = new QDoubleSpinBox;
        impl.setpoint->setObjectName("deviceSetpoint");
        impl.setpoint->setFixedHeight(24);
        impl.setpoint->setRange(0, 100);
        impl.setpoint->setDecimals(1);
        impl.setpoint->setSuffix(" %");
        side->addWidget(impl.setpoint);
        impl.open = new QPushButton(QStringLiteral("打开"));
        impl.close = new QPushButton(QStringLiteral("关闭"));
        impl.stop = new QPushButton(QStringLiteral("停止动作"));
        impl.reset = new QPushButton(QStringLiteral("故障复位"));
        impl.apply = new QPushButton(QStringLiteral("应用开度"));
        impl.open->setObjectName("deviceOpenButton");
        impl.close->setObjectName("deviceCloseButton");
        impl.stop->setObjectName("deviceStopButton");
        impl.reset->setObjectName("deviceResetButton");
        impl.apply->setObjectName("deviceApplyButton");
        auto *deviceButtons = new QGridLayout;
        deviceButtons->setSpacing(3);
        deviceButtons->addWidget(impl.open, 0, 0);
        deviceButtons->addWidget(impl.close, 0, 1);
        deviceButtons->addWidget(impl.stop, 1, 0);
        deviceButtons->addWidget(impl.reset, 1, 1);
        deviceButtons->addWidget(impl.apply, 2, 0, 1, 2);
        side->addLayout(deviceButtons);
        for (auto *button : {impl.open, impl.close, impl.stop, impl.reset, impl.apply})
        {
            button->hide();
        }
        impl.setpoint->hide();
        impl.pressureControl = new QPushButton(QStringLiteral("手动模式"));
        impl.pressureControl->setObjectName("pumpControlMode");
        impl.pressureControl->setCheckable(true);
        side->addWidget(impl.pressureControl);
        impl.pressureControl->hide();
        impl.frequencyTargetLabel = new QLabel(QStringLiteral("手动频率"));
        side->addWidget(impl.frequencyTargetLabel);
        impl.frequencyTargetLabel->hide();
        side->addWidget(impl.setpoint);
        impl.pressureTargetLabel = new QLabel(QStringLiteral("自动目标压力（kgf/cm²）"));
        side->addWidget(impl.pressureTargetLabel);
        impl.pressureTargetLabel->hide();
        impl.pressureTarget = new QDoubleSpinBox;
        impl.pressureTarget->setObjectName("pressureTargetDraft");
        impl.pressureTarget->setFixedHeight(24);
        impl.pressureTarget->setRange(0.0, 25.0);
        impl.pressureTarget->setDecimals(2);
        impl.pressureTarget->setSingleStep(1.0);
        impl.pressureTargetLabel->setBuddy(impl.pressureTarget);
        side->addWidget(impl.pressureTarget);
        impl.pressureTarget->hide();
        impl.result = new QLabel(QStringLiteral("尚无操作请求"));
        impl.result->setWordWrap(true);
        side->addWidget(impl.result);
        auto *confirmResult = new QPushButton(QStringLiteral("已核对现场状态"));
        confirmResult->setObjectName("confirmUncertainResult");
        confirmResult->hide();
        side->addWidget(confirmResult);
        side->addStretch();
        auto *deviceScroll = new QScrollArea;
        deviceScroll->setObjectName("overviewDeviceScroll");
        deviceScroll->setFrameShape(QFrame::NoFrame);
        deviceScroll->setWidgetResizable(true);
        deviceScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        deviceScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        deviceScroll->setMinimumHeight(190);
        deviceScroll->setWidget(deviceControls);
        sidebarLayout->addWidget(deviceScroll, 4);
        auto *horizontalDivider = new QFrame;
        horizontalDivider->setObjectName("overviewHorizontalDivider");
        horizontalDivider->setFixedHeight(2);
        horizontalDivider->setStyleSheet("background: #9aafb2;");
        sidebarLayout->addWidget(horizontalDivider);
        auto *automationPanel = new QWidget;
        automationPanel->setObjectName("overviewAutomationPanel");
        const QString testButtonStyle = QStringLiteral("QPushButton { min-height: 30px; padding: 2px 6px; font-size: 14px; }");
        automationPanel->setStyleSheet(testButtonStyle);
        automationPanel->setMinimumHeight(100);
        auto *automationLayout = new QVBoxLayout(automationPanel);
        automationLayout->setContentsMargins(10, 4, 2, 2);
        automationLayout->setSpacing(2);
        auto *automationHeading = new QLabel(QStringLiteral("自动测试准备"));
        automationHeading->setFont(QFont("Microsoft YaHei UI", 14, QFont::DemiBold));
        automationLayout->addWidget(automationHeading);
        impl.recipeLine = new QComboBox;
        impl.recipeLine->setObjectName("testRecipeLine");
        for (const QString &line : {QStringLiteral("DN25"), QStringLiteral("DN50"), QStringLiteral("DN100")})
            impl.recipeLine->addItem(line, line);
        auto *lineLabel = new QLabel(QStringLiteral("产线"));
        lineLabel->setBuddy(impl.recipeLine);
        auto *lineRow = new QHBoxLayout;
        lineRow->addWidget(lineLabel);
        lineRow->addWidget(impl.recipeLine, 1);
        automationLayout->addLayout(lineRow);
        impl.dn25Model = new QComboBox;
        impl.dn25Model->setObjectName("dn25RecipeModel");
        auto *modelLabel = new QLabel(QStringLiteral("产品型号"));
        modelLabel->setBuddy(impl.dn25Model);
        auto *modelRow = new QHBoxLayout;
        modelRow->addWidget(modelLabel);
        modelRow->addWidget(impl.dn25Model, 1);
        automationLayout->addLayout(modelRow);
        auto *parameterGrid = new QGridLayout;
        parameterGrid->setHorizontalSpacing(4);
        parameterGrid->setVerticalSpacing(2);
        parameterGrid->setColumnStretch(1, 1);
        parameterGrid->setColumnStretch(3, 1);
        const auto addParameterField = [parameterGrid](const QString &name, QWidget *field, int row, int column)
        {
            auto *label = new QLabel(name);
            label->setBuddy(field);
            label->setWordWrap(true);
            field->setMaximumWidth(88);
            field->setFixedHeight(28);
            parameterGrid->addWidget(label, row, column);
            parameterGrid->addWidget(field, row, column + 1, Qt::AlignVCenter);
        };
        const auto addPressureField = [&impl, addParameterField](int index, const QString &name, int row, int column)
        {
            auto *field = impl.dn25Draft[index] = new QDoubleSpinBox;
            field->setObjectName(QStringLiteral("dn25Target%1").arg(index == 2 ? 3 : index));
            field->setRange(index == 2 ? -1.0 : 0.0, 25.0);
            field->setDecimals(2);
            field->setSpecialValueText(QStringLiteral("未填写"));
            field->setButtonSymbols(QAbstractSpinBox::NoButtons);
            field->setValue(index == 2 ? -1.0 : 0.0);
            addParameterField(name, field, row, column);
        };
        const auto addMeasureField = [this, &impl, addParameterField](int index, const QString &name, int row, int column)
        {
            auto *field = impl.measureDraft[index] = new QLineEdit;
            field->setObjectName(QStringLiteral("autoMeasure%1").arg(index));
            addParameterField(name, field, row, column);
            connect(field, &QLineEdit::textChanged, this, [this]
                    { m_impl->refreshControls(); });
        };
        addPressureField(0, QStringLiteral("高压 (kgf/cm²)"), 0, 0);
        addPressureField(1, QStringLiteral("低压 (kgf/cm²)"), 0, 2);
        addMeasureField(0, QStringLiteral("耐压时长 (ms)"), 1, 0);
        addMeasureField(1, QStringLiteral("耐压限值 (kgf/cm²)"), 1, 2);
        addMeasureField(2, QStringLiteral("高压内泄漏时长 (ms)"), 2, 0);
        addPressureField(2, QStringLiteral("高压内泄漏限值 (kgf/cm²)"), 2, 2);
        addMeasureField(3, QStringLiteral("低压内泄漏时长 (ms)"), 3, 0);
        addMeasureField(4, QStringLiteral("低压内泄漏限值 (kgf/cm²)"), 3, 2);
        automationLayout->addLayout(parameterGrid);
        impl.dn25RecipeStatus = new QLabel(QStringLiteral("选择型号后读取配方表"));
        impl.dn25RecipeStatus->setObjectName("dn25RecipeStatus");
        impl.dn25RecipeStatus->setWordWrap(true);
        automationLayout->addWidget(impl.dn25RecipeStatus);
        impl.dn25Staged = new QLabel(QStringLiteral("暂存状态未知"));
        impl.dn25Staged->setWordWrap(true);
        automationLayout->addWidget(impl.dn25Staged);
        impl.dn25Submit = new QPushButton(QStringLiteral("1. 下发测试参数"));
        impl.dn25Submit->setObjectName("dn25Submit");
        impl.dn25Submit->setEnabled(false);
        automationLayout->addWidget(impl.dn25Submit);
        auto *pumpButtons = new QHBoxLayout;
        auto *largePump = impl.testLargePump = new QPushButton(QStringLiteral("2. 使用大泵"));
        largePump->setObjectName("testUseLargePump");
        largePump->setEnabled(false);
        largePump->setToolTip(QStringLiteral("按已下发的高压目标请求大泵建压"));
        pumpButtons->addWidget(largePump);
        auto *smallPump = impl.testSmallPump = new QPushButton(QStringLiteral("使用小泵"));
        smallPump->setObjectName("testUseSmallPump");
        smallPump->setEnabled(false);
        smallPump->setToolTip(QStringLiteral("按已下发的高压目标请求小泵建压；需先完成小泵压力频率标定"));
        pumpButtons->addWidget(smallPump);
        automationLayout->addLayout(pumpButtons);
        auto *stopPump = impl.testStopPump = new QPushButton(QStringLiteral("停止建压"));
        stopPump->setObjectName("testStopLargePump");
        const QString stopButtonStyle = QStringLiteral(
            "QPushButton { background-color: #b83232; color: white; border: 1px solid #962727; }"
            "QPushButton:hover { background-color: #a42b2b; }"
            "QPushButton:pressed { background-color: #862121; }"
            "QPushButton:focus { border: 1px solid #551717; }"
            "QPushButton:disabled { background-color: #f4dddd; color: #794949; border-color: #dbb8b8; }");
        stopPump->setStyleSheet(stopButtonStyle);
        stopPump->setEnabled(false);
        automationLayout->addWidget(stopPump);
        auto *pumpCommandStatus = new QLabel(QStringLiteral("建压请求：未发送"));
        pumpCommandStatus->setWordWrap(true);
        automationLayout->addWidget(pumpCommandStatus);
        impl.pumpFeedback = new QLabel(QStringLiteral("水泵反馈：无效"));
        impl.pumpFeedback->setObjectName("testPumpFeedback");
        impl.pumpFeedback->setWordWrap(true);
        automationLayout->addWidget(impl.pumpFeedback);
        const auto sendPumpCommand = [this, pumpCommandStatus](int operation, int device, double target)
        {
            pumpCommandStatus->setText(operation == 12 ? QStringLiteral("停止请求：正在发送")
                                       : device == 1   ? QStringLiteral("小泵建压请求：正在发送")
                                                       : QStringLiteral("建压请求：正在发送"));
            QMetaObject::invokeMethod(m_impl->worker, [worker = m_impl->worker, operation, device, target]
                                      { worker->submit(operation, device, target); }, Qt::QueuedConnection);
        };
        const auto stopPumpCommand = [sendPumpCommand]
        { sendPumpCommand(12, 2, 0); };
        connect(largePump, &QPushButton::clicked, this, [this, sendPumpCommand]
                { sendPumpCommand(11, m_impl->recipeLine->currentData().toString().mid(2).toInt(), m_impl->dn25Draft[0]->value()); });
        connect(smallPump, &QPushButton::clicked, this, [this, sendPumpCommand]
                { sendPumpCommand(11, 1, m_impl->dn25Draft[0]->value()); });
        connect(stopPump, &QPushButton::clicked, this, stopPumpCommand);
        connect(impl.worker, &OverviewWorker::result, pumpCommandStatus, &QLabel::setText);
        const auto updateRecipe = [this]
        {
            auto &state = *m_impl;
            const QString line = state.recipeLine->currentData().toString();
            const QString model = state.dn25Model->currentData().toString();
            const auto found = state.dn25Recipes.find({line, model});
            state.dn25RecipeAvailable = false;
            for (int index = 0; index < 5; ++index)
            {
                const QSignalBlocker blocker(state.measureDraft[index]);
                state.measureDraft[index]->setText(found == state.dn25Recipes.end() ? QString() : found->second.measure[index]);
            }
            if (found == state.dn25Recipes.end())
            {
                state.dn25RecipeStatus->setText(QStringLiteral("配方 CSV 未找到或格式不正确"));
                for (int index = 0; index < 3; ++index)
                {
                    const QSignalBlocker blocker(state.dn25Draft[index]);
                    state.dn25Draft[index]->setValue(index == 2 ? -1.0 : 0.0);
                }
            }
            else
            {
                const auto &recipe = found->second;
                const int device = line.mid(2).toInt();
                const bool valuesValid = overviewTargetsValid(device, recipe.values);
                state.dn25RecipeAvailable = true;
                for (int index = 0; index < 3; ++index)
                {
                    const QSignalBlocker blocker(state.dn25Draft[index]);
                    const double value = recipe.values[index == 2 ? 3 : index];
                    const double minimum = index == 2 ? 0.0 : 0.5;
                    state.dn25Draft[index]->setValue(std::isfinite(value) && value >= minimum && value <= 25.0
                                                         ? value
                                                         : (index == 2 ? -1.0 : 0.0));
                }
                state.dn25RecipeStatus->setText(!valuesValid ? QStringLiteral("配方未填写完整或数值超出范围")
                                                             : QStringLiteral("%1 / %2 配方已载入").arg(line, model));
            }
            state.refreshControls();
        };
        connect(impl.dn25Model, &QComboBox::currentIndexChanged, this, [updateRecipe](int)
                { updateRecipe(); });
        const auto updateModels = [this, updateRecipe]
        {
            auto &state = *m_impl;
            const QSignalBlocker blocker(state.dn25Model);
            state.dn25Model->clear();
            const QString line = state.recipeLine->currentData().toString();
            for (const auto &entry : state.dn25Recipes)
                if (entry.first.first == line)
                    state.dn25Model->addItem(entry.first.second, entry.first.second);
            if (state.dn25Model->count() == 0)
                state.dn25Model->addItem(QStringLiteral("无可用配方"), QString());
            updateRecipe();
        };
        connect(impl.recipeLine, &QComboBox::currentIndexChanged, this, [updateModels](int)
                { updateModels(); });
        updateModels();
        for (auto *field : impl.dn25Draft)
            connect(field, &QDoubleSpinBox::valueChanged, this, [this]
                    {
                if (m_impl->dn25RecipeAvailable) {
                    const DN25Targets targets = m_impl->draftTargets();
                    const int device = m_impl->recipeLine->currentData().toString().mid(2).toInt();
                    m_impl->dn25RecipeStatus->setText(overviewTargetsValid(device, targets)
                        ? QStringLiteral("参数校验通过")
                        : QStringLiteral("手动参数未填写完整或数值超出范围"));
                }
            m_impl->refreshControls(); });
        connect(impl.dn25Submit, &QPushButton::clicked, this, [this]
                {
            auto &state = *m_impl;
            const DN25Targets targets = state.draftTargets();
            OverviewMeasureSettings measure{};
            if (!state.draftMeasure(measure)) return;
            const int device = state.recipeLine->currentData().toString().mid(2).toInt();
            QMetaObject::invokeMethod(state.worker, [worker = state.worker, targets, device, measure] { worker->submit(9, device, 0, &targets, nullptr, {}, false, &measure); }, Qt::QueuedConnection); });
        automationLayout->addStretch();
        auto *qualityPanel = new QWidget;
        qualityPanel->setObjectName("overviewQualityPanel");
        qualityPanel->setStyleSheet(testButtonStyle);
        auto *qualityLayout = new QVBoxLayout(qualityPanel);
        qualityLayout->setContentsMargins(10, 4, 2, 2);
        qualityLayout->setSpacing(2);
        auto *lifetimeHeading = new QLabel(QStringLiteral("寿命测试"));
        lifetimeHeading->setFont(QFont("Microsoft YaHei UI", 14, QFont::DemiBold));
        qualityLayout->addWidget(lifetimeHeading);
        auto *lifetimeGrid = new QGridLayout;
        lifetimeGrid->setHorizontalSpacing(6);
        lifetimeGrid->setVerticalSpacing(3);
        lifetimeGrid->setColumnStretch(4, 1);
        qualityLayout->addLayout(lifetimeGrid);
        impl.lifetimeLine = new QComboBox;
        impl.lifetimeLine->setObjectName("lifetimeLine");
        for (const QString &line : {QStringLiteral("DN25"), QStringLiteral("DN50"), QStringLiteral("DN100")})
            impl.lifetimeLine->addItem(line, line);
        impl.lifetimeLine->setCurrentIndex(impl.lifetimeLine->findData(QStringLiteral("DN100")));
        lifetimeGrid->addWidget(new QLabel(QStringLiteral("产线")), 0, 0);
        lifetimeGrid->addWidget(impl.lifetimeLine, 0, 1, Qt::AlignLeft);
        impl.lifetimeRecipe = new QComboBox;
        impl.lifetimeRecipe->setObjectName("lifetimeRecipe");
        impl.lifetimeRecipe->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        impl.lifetimeRecipe->setMinimumWidth(90);
        impl.lifetimeRecipe->setMaximumWidth(122);
        lifetimeGrid->addWidget(new QLabel(QStringLiteral("产品")), 0, 2);
        lifetimeGrid->addWidget(impl.lifetimeRecipe, 0, 3);
        impl.lifetimeHighPressure = new QDoubleSpinBox;
        impl.lifetimeHighPressure->setObjectName("lifetimeHighPressure");
        impl.lifetimeHighPressure->setRange(0.5, 25.0);
        impl.lifetimeHighPressure->setDecimals(2);
        impl.lifetimeHighPressure->setSingleStep(1.0);
        impl.lifetimeHighPressure->setSuffix(QStringLiteral(" kgf/cm²"));
        impl.lifetimeHighPressure->setMaximumWidth(108);
        lifetimeGrid->addWidget(new QLabel(QStringLiteral("高压目标")), 1, 0);
        lifetimeGrid->addWidget(impl.lifetimeHighPressure, 1, 1);
        const std::array lifetimeLabels{QStringLiteral("通电间隔"), QStringLiteral("断电间隔"),
                                        QStringLiteral("验流间隔"), QStringLiteral("累计次数")};
        const std::array lifetimeNames{"lifetimeEnergizedTime", "lifetimeCycleInterval",
                                       "lifetimeFlowCheckEvery", "lifetimeTargetOpenCount"};
        const std::array lifetimeDefaults{5.0, 5.0, 1000.0, 200000.0};
        const std::array lifetimeRows{2, 2, 3, 1};
        const std::array lifetimeColumns{0, 2, 0, 2};
        for (std::size_t index = 0; index < lifetimeLabels.size(); ++index)
        {
            auto *input = new QDoubleSpinBox;
            const bool duration = index < 2;
            input->setObjectName(lifetimeNames[index]);
            input->setDecimals(duration ? 3 : 0);
            input->setRange(duration ? 0.001 : 1.0, duration ? 4294967.295 : 4294967295.0);
            input->setSuffix(duration ? QStringLiteral(" 秒") : QStringLiteral(" 次"));
            input->setValue(lifetimeDefaults[index]);
            input->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            input->setMinimumWidth(90);
            input->setMaximumWidth(108);
            impl.lifetimeSettings[index] = input;
            auto *label = new QLabel(lifetimeLabels[index]);
            label->setBuddy(input);
            const int row = lifetimeRows[index];
            const int column = lifetimeColumns[index];
            lifetimeGrid->addWidget(label, row, column);
            lifetimeGrid->addWidget(input, row, column + 1);
        }
        impl.lifetimeCount = new QLabel(QStringLiteral("PLC 累计开阀次数：未同步"));
        impl.lifetimeCount->setObjectName("lifetimeOpenCount");
        impl.lifetimeCount->setWordWrap(true);
        qualityLayout->addWidget(impl.lifetimeCount);
        impl.lifetimeSubmit = new QPushButton(QStringLiteral("下发寿命参数"));
        impl.lifetimeSubmit->setObjectName("lifetimeSubmit");
        impl.lifetimeSubmit->setEnabled(false);
        impl.lifetimeStop = new QPushButton(QStringLiteral("停止寿命测试"));
        impl.lifetimeStop->setObjectName("lifetimeStop");
        impl.lifetimeStop->setStyleSheet(stopButtonStyle);
        impl.lifetimeStop->setEnabled(false);
        auto *lifetimeActions = new QHBoxLayout;
        lifetimeActions->setSpacing(6);
        lifetimeActions->addWidget(impl.lifetimeSubmit);
        lifetimeActions->addWidget(impl.lifetimeStop);
        lifetimeActions->addStretch();
        qualityLayout->addLayout(lifetimeActions);
        auto *lifetimeCommandStatus = new QLabel;
        lifetimeCommandStatus->setObjectName("lifetimeCommandStatus");
        lifetimeCommandStatus->setWordWrap(true);
        const auto showLifetimeFeedback = [lifetimeCommandStatus](int device, const QString &message)
        {
            lifetimeCommandStatus->setText(QStringLiteral("DN%1 操作反馈：%2").arg(device).arg(message));
        };
        connect(impl.lifetimeStop, &QPushButton::clicked, this, [this, showLifetimeFeedback]
                { const int device = m_impl->selectedLifetimeDevice();
                                    showLifetimeFeedback(device, QStringLiteral("正在发送停止请求…"));
                                    QMetaObject::invokeMethod(m_impl->worker, [worker = m_impl->worker, device]
                                                                                        { worker->submit(13, device, 0); }, Qt::QueuedConnection); });
        impl.lifetimeStatus = new QLabel(QStringLiteral("实际开始请在对应产线 HMI 点击开始"));
        impl.lifetimeStatus->setObjectName("lifetimeStatus");
        impl.lifetimeStatus->setWordWrap(true);
        qualityLayout->addWidget(impl.lifetimeStatus);
        qualityLayout->addWidget(lifetimeCommandStatus);
        const auto updateLifetimeRecipe = [this]
        {
            const auto key = m_impl->lifetimeRecipe->currentData().toString().split(QLatin1Char('\n'));
            if (key.size() != 2)
            {
                m_impl->refreshControls();
                return;
            }
            const auto found = m_impl->dn25Recipes.find({key.at(0), key.at(1)});
            if (found != m_impl->dn25Recipes.end())
            {
                const QSignalBlocker blocker(m_impl->lifetimeHighPressure);
                m_impl->lifetimeHighPressure->setValue(found->second.values[0]);
            }
            m_impl->refreshControls();
        };
        connect(impl.lifetimeRecipe, &QComboBox::currentIndexChanged, this, [updateLifetimeRecipe](int)
                { updateLifetimeRecipe(); });
        const auto updateLifetimeModels = [this, updateLifetimeRecipe]
        {
            auto &state = *m_impl;
            const QString line = state.lifetimeLine->currentData().toString();
            const QSignalBlocker blocker(state.lifetimeRecipe);
            state.lifetimeRecipe->clear();
            for (const auto &entry : state.dn25Recipes)
                if (entry.first.first == line)
                    state.lifetimeRecipe->addItem(entry.first.second,
                                                  entry.first.first + QStringLiteral("\n") + entry.first.second);
            if (state.lifetimeRecipe->count() == 0)
                state.lifetimeRecipe->addItem(QStringLiteral("无可用配方"), QString());
            updateLifetimeRecipe();
        };
        connect(impl.lifetimeLine, &QComboBox::currentIndexChanged, this, [updateLifetimeModels](int)
                { updateLifetimeModels(); });
        connect(impl.lifetimeRecipe, &QComboBox::currentIndexChanged, this, [updateLifetimeRecipe](int)
                { updateLifetimeRecipe(); });
        connect(impl.lifetimeHighPressure, &QDoubleSpinBox::valueChanged, this, [this]
                { m_impl->refreshControls(); });
        connect(impl.lifetimeSubmit, &QPushButton::clicked, this, [this, showLifetimeFeedback]

                {
            auto &state = *m_impl;
            const int device = state.selectedLifetimeDevice();
            const auto selected = state.lifetimeRecipe->currentData().toString().split(QLatin1Char('\n'));
            if (selected.size() != 2) {
                showLifetimeFeedback(device, QStringLiteral("未选择有效寿命配方"));
                return;
            }
            const auto found = state.dn25Recipes.find({selected.at(0), selected.at(1)});
            if (found == state.dn25Recipes.end()) {
                showLifetimeFeedback(device, QStringLiteral("配方不存在"));
                return;
            }
            DN25Targets targets = found->second.values;
            targets[0] = state.lifetimeHighPressure->value();
            const auto &defaults = found->second.measure;
            const auto durationOrDefault = [](const QString &text)
            {
                const auto duration = text.toUInt();
                return duration > 0 ? duration : 30000u;
            };
            const auto limitOrDefault = [fallback = static_cast<float>(targets[3])](const QString &text)
            {
                bool parsed = false;
                const auto limit = text.toFloat(&parsed);
                return parsed && std::isfinite(limit) && limit >= 0 ? limit : fallback;
            };
            const OverviewMeasureSettings measure{
                durationOrDefault(defaults[0]), limitOrDefault(defaults[1]),
                durationOrDefault(defaults[2]), durationOrDefault(defaults[3]), limitOrDefault(defaults[4])};
            const OverviewLifetimeSettings lifetime{
                static_cast<uint32_t>(std::llround(state.lifetimeSettings[0]->value() * 1000.0)),
                static_cast<uint32_t>(std::llround(state.lifetimeSettings[1]->value() * 1000.0)),
                static_cast<uint32_t>(state.lifetimeSettings[2]->value()),
                static_cast<uint32_t>(state.lifetimeSettings[3]->value())};
            const auto model = selected.at(1);
            quint32 previousCount = 0;
            bool historyReady = false;
            QMetaObject::invokeMethod(state.worker, [worker = state.worker, device, model, &previousCount, &historyReady]
                                      { historyReady = worker->readLifetimeHistory(device, model, previousCount); }, Qt::BlockingQueuedConnection);
            if (!historyReady) {
                showLifetimeFeedback(device, QStringLiteral("无法核对 PC 寿命历史，未发送"));
                return;
            }
            bool resume = false;
            if (previousCount > 0) {
                QMessageBox question(this);
                question.setWindowTitle(QStringLiteral("DN%1 寿命测试").arg(device));
                question.setText(QStringLiteral("型号 %1 已累计 %2 次，是否继续累计？").arg(model).arg(previousCount));
                auto *continueButton = question.addButton(QStringLiteral("继续计数"), QMessageBox::YesRole);
                auto *restartButton = question.addButton(QStringLiteral("从 0 开始"), QMessageBox::NoRole);
                question.addButton(QMessageBox::Cancel);
                question.setDefaultButton(previousCount < lifetime[3] ? continueButton : restartButton);
                question.exec();
                if (question.clickedButton() != continueButton && question.clickedButton() != restartButton)
                    return;
                resume = question.clickedButton() == continueButton;
            }
            showLifetimeFeedback(device, QStringLiteral("寿命参数正在下发…"));
            QMetaObject::invokeMethod(state.worker, [worker = state.worker, targets, model, device, lifetime, resume, measure]
                                      { worker->submit(9, device, 0, &targets, &lifetime, model, resume, &measure); }, Qt::QueuedConnection); });
        auto *lifetimePumpActions = new QHBoxLayout;
        lifetimePumpActions->setSpacing(6);
        impl.lifetimeLargePump = new QPushButton(QStringLiteral("使用大泵"));
        impl.lifetimeLargePump->setObjectName("lifetimeUseLargePump");
        impl.lifetimeLargePump->setToolTip(largePump->toolTip());
        impl.lifetimeSmallPump = new QPushButton(smallPump->text());
        impl.lifetimeSmallPump->setObjectName("lifetimeUseSmallPump");
        impl.lifetimeSmallPump->setToolTip(smallPump->toolTip());
        impl.lifetimeStopPump = new QPushButton(stopPump->text());
        impl.lifetimeStopPump->setObjectName("lifetimeStopPump");
        impl.lifetimeStopPump->setStyleSheet(stopButtonStyle);
        for (auto *button : {impl.lifetimeLargePump, impl.lifetimeSmallPump, impl.lifetimeStopPump})
        {
            button->setEnabled(false);
            lifetimePumpActions->addWidget(button);
        }
        lifetimePumpActions->addStretch();
        qualityLayout->addLayout(lifetimePumpActions);
        impl.lifetimePumpFeedback = new QLabel(QStringLiteral("水泵反馈：无效"));
        impl.lifetimePumpFeedback->setObjectName("lifetimePumpFeedback");
        impl.lifetimePumpFeedback->setWordWrap(true);
        qualityLayout->addWidget(impl.lifetimePumpFeedback);
        connect(impl.lifetimeLargePump, &QPushButton::clicked, this, [this, sendPumpCommand]
                { sendPumpCommand(11, m_impl->selectedLifetimeDevice(), m_impl->lifetimeHighPressure->value()); });
        connect(impl.lifetimeSmallPump, &QPushButton::clicked, this, [this, sendPumpCommand]
                { sendPumpCommand(11, 1, m_impl->lifetimeHighPressure->value()); });
        connect(impl.lifetimeStopPump, &QPushButton::clicked, this, stopPumpCommand);
        updateLifetimeModels();
        qualityLayout->addStretch();
        auto *recordsLayout = new QVBoxLayout(recordsPage);
        auto *recordsHeading = new QLabel(QStringLiteral("自动测试记录"));
        recordsHeading->setFont(QFont("Microsoft YaHei UI", 12, QFont::DemiBold));

        recordsLayout->addWidget(recordsHeading);
        auto *recordFilters = new QHBoxLayout;
        recordFilters->setSpacing(8);
        impl.recordLine = new QComboBox;

        impl.recordLine->setObjectName("autoTestLineFilter");
        impl.recordLine->setFixedWidth(96);
        impl.recordLine->addItem(QStringLiteral("全部产线"), QString());
        for (const QString &line : {QStringLiteral("DN25"), QStringLiteral("DN50"), QStringLiteral("DN100")})
            impl.recordLine->addItem(line, line);
        impl.recordModel = new QComboBox;
        impl.recordModel->setObjectName("autoTestModelFilter");
        impl.recordModel->setFixedWidth(132);
        impl.recordModel->addItem(QStringLiteral("全部型号"), QString());
        recordFilters->addWidget(impl.recordLine);
        recordFilters->addWidget(impl.recordModel);
        impl.autoTestRuns = new QComboBox;
        impl.autoTestRuns->setObjectName("autoTestRunList");
        impl.autoTestRuns->setFixedWidth(224);
        auto *refreshRecords = new QPushButton(QStringLiteral("刷新"));
        refreshRecords->setObjectName("autoTestRefresh");
        recordFilters->addWidget(impl.autoTestRuns);
        recordFilters->addWidget(refreshRecords);
        recordFilters->addStretch();
        recordsLayout->addLayout(recordFilters);
        impl.autoTestSummary = new QLabel(QStringLiteral("尚未查询测试记录"));
        impl.autoTestSummary->setObjectName("autoTestSummary");
        impl.autoTestSummary->setTextFormat(Qt::PlainText);
        impl.autoTestSummary->setTextInteractionFlags(Qt::TextSelectableByMouse);
        impl.autoTestSummary->setWordWrap(true);
        recordsLayout->addWidget(impl.autoTestSummary);
        impl.autoTestStages = new QTableWidget(0, 7);
        impl.autoTestStages->setObjectName("autoTestStageTable");
        impl.autoTestStages->setHorizontalHeaderLabels({QStringLiteral("阶段"), QStringLiteral("结果"), QStringLiteral("开始时间"), QStringLiteral("结束时间"),
                                                        QStringLiteral("耗时"), QStringLiteral("测量与判定"), QStringLiteral("故障码 / 说明")});
        impl.autoTestStages->setEditTriggers(QAbstractItemView::NoEditTriggers);
        impl.autoTestStages->setSelectionBehavior(QAbstractItemView::SelectRows);
        impl.autoTestStages->verticalHeader()->hide();
        impl.autoTestStages->setMinimumHeight(110);
        impl.autoTestStages->setAlternatingRowColors(true);
        auto *stageHeader = impl.autoTestStages->horizontalHeader();
        stageHeader->setSectionResizeMode(QHeaderView::ResizeToContents);
        stageHeader->setSectionResizeMode(5, QHeaderView::Stretch);
        stageHeader->setSectionResizeMode(6, QHeaderView::Stretch);
        recordsLayout->addWidget(impl.autoTestStages, 1);
        auto *automationScroll = new QScrollArea;
        automationScroll->setObjectName("overviewAutomationScroll");
        automationScroll->setFrameShape(QFrame::NoFrame);
        automationScroll->setWidgetResizable(true);
        automationScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        automationScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        automationScroll->setWidget(automationPanel);
        auto *qualityScroll = new QScrollArea;
        qualityScroll->setObjectName("overviewQualityScroll");
        qualityScroll->setFrameShape(QFrame::NoFrame);
        qualityScroll->setWidgetResizable(true);
        qualityScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        qualityScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        qualityScroll->setWidget(qualityPanel);
        auto *modeTabs = new QTabWidget;
        modeTabs->setObjectName("overviewModeTabs");
        modeTabs->addTab(automationScroll, QStringLiteral("生产模式"));
        modeTabs->addTab(qualityScroll, QStringLiteral("寿命测试"));
        sidebarLayout->addWidget(modeTabs, 6);
        rightPaneLayout->addWidget(sidebar, 1);
        layout->addWidget(rightPane);
        impl.worker->moveToThread(&impl.thread);
        connect(&impl.thread, &QThread::finished, impl.worker, &QObject::deleteLater);
        connect(impl.worker, &OverviewWorker::image, this, [this](const QByteArray &image, bool ready, const QString &requestState)
                { m_impl->snapshotDeferred = false; m_impl->localRequestState = requestState; m_impl->updateImage(image, ready); });
        connect(impl.worker, &OverviewWorker::snapshotDeferred, this, [this]
                { m_impl->snapshotDeferred = true; m_impl->refreshControls(); });
        connect(impl.worker, &OverviewWorker::uncertainChanged, this, [this](bool uncertain)
                { m_impl->requestUncertain = uncertain; m_impl->refreshControls(); });
        connect(impl.worker, &OverviewWorker::state, this, [this](bool connected, const QString &message)
                {
            const QString status = connected ? QStringLiteral("PLC 在线") : QStringLiteral("PLC 未连接");
            const QString text = message.isEmpty() ? status : status + QStringLiteral("：") + message;
            if (m_impl->plcStatus->text() != text) m_impl->plcStatus->setText(text);
            const QString style = connected
                ? "QLabel#overviewPlcStatus { padding: 5px 8px; background: #e8eeee; color: #344b50; }"
                : "QLabel#overviewPlcStatus { padding: 5px 8px; background: #f7e7e4; color: #8c3028; }";
            if (m_impl->plcStatus->styleSheet() != style) m_impl->plcStatus->setStyleSheet(style); });
        connect(impl.worker, &OverviewWorker::result, impl.result, &QLabel::setText);
        connect(impl.worker, &OverviewWorker::lifetimeCommandStatus, lifetimeCommandStatus, showLifetimeFeedback);
        connect(impl.worker, &OverviewWorker::autoTestRecords, this, [this](const QJsonObject &data)
                {
            auto &state = *m_impl;
            if (data.value("filter_line").toString() != state.recordLine->currentData().toString() ||
                data.value("filter_model").toString() != state.recordModel->currentData().toString()) return;
            const QString error = data.value("error").toString();
            if (!error.isEmpty()) { state.autoTestSummary->setText(error); state.autoTestStages->setRowCount(0); return; }
            const auto timeText = [](qint64 timestamp) {
                return timestamp > 0 ? QDateTime::fromMSecsSinceEpoch(timestamp).toString("yyyy-MM-dd HH:mm:ss") : QStringLiteral("未记录");
            };
            const auto statusText = [](const QString &status) {
                if (status == QStringLiteral("PASS")) return QStringLiteral("通过");
                if (status == QStringLiteral("FAIL")) return QStringLiteral("不合格");
                if (status == QStringLiteral("ABORT")) return QStringLiteral("中止");
                if (status == QStringLiteral("FAULT")) return QStringLiteral("故障");
                if (status == QStringLiteral("RUNNING")) return QStringLiteral("进行中");
                if (status == QStringLiteral("SKIPPED")) return QStringLiteral("跳过");
                if (status == QStringLiteral("PENDING")) return QStringLiteral("未记录判定");
                return status;
            };
            const QSignalBlocker blockModel(state.recordModel);
            const QString selectedModel = state.recordModel->currentData().toString();
            state.recordModel->clear();
            state.recordModel->addItem(QStringLiteral("全部型号"), QString());
            for (const auto &entry : data.value("product_models").toArray()) {
                const QString model = entry.toString(); state.recordModel->addItem(model, model);
            }
            const int modelIndex = state.recordModel->findData(selectedModel);
            state.recordModel->setCurrentIndex(modelIndex >= 0 ? modelIndex : 0);
            const QSignalBlocker blockSelection(state.autoTestRuns);
            const auto runs = data.value("runs").toArray();
            state.autoTestRuns->clear();
            for (const auto &entry : runs) {
                const auto run = entry.toObject();
                const QString id = run.value("id").toString();
                state.autoTestRuns->addItem(QStringLiteral("%1  ·  %2").arg(id, statusText(run.value("status").toString())), id);
            }
            const auto selected = data.value("selected").toObject();
            state.autoTestRuns->setCurrentIndex(state.autoTestRuns->findData(selected.value("id").toString()));
            if (selected.isEmpty()) {
                state.autoTestSummary->setText(QStringLiteral("暂无自动测试记录"));
                state.autoTestStages->setRowCount(0);
                return;
            }
            const int count = selected.value("snapshot_count").toInt(-1);
            QString summary = QStringLiteral("作业 %1  ·  工位 %2  ·  %3  ·  %4\n开始：%5    结束：%6    趋势快照：%7 帧")
                .arg(selected.value("id").toString(), selected.value("line").toString(),
                     selected.value("product_model").toString().isEmpty() ? QStringLiteral("型号未知") : selected.value("product_model").toString(),
                     statusText(selected.value("status").toString()),
                     timeText(static_cast<qint64>(selected.value("started_at_ms").toDouble())),
                     timeText(static_cast<qint64>(selected.value("ended_at_ms").toDouble())),
                     count < 0 ? QStringLiteral("未知") : QString::number(count));
            const QString message = selected.value("message").toString();
            if (!message.isEmpty()) summary += QStringLiteral("\n结束说明：%1").arg(message);
            const auto stages = selected.value("stages").toArray();
            if (stages.isEmpty()) summary += QStringLiteral("\n无阶段记录");
            state.autoTestSummary->setText(summary);
            const QMap<QString, QString> stageNames{
                {QStringLiteral("high_pressure_open"), QStringLiteral("高压开阀")},
                {QStringLiteral("high_pressure_leak"), QStringLiteral("高压内泄漏")},
                {QStringLiteral("low_pressure_open"), QStringLiteral("低压开阀")},
                {QStringLiteral("low_pressure_leak"), QStringLiteral("低压泄漏")},
                {QStringLiteral("cv_calculation"), QStringLiteral("CV 计算")}};
            state.autoTestStages->setRowCount(stages.size());
            for (int row = 0; row < stages.size(); ++row) {
                const auto stage = stages.at(row).toObject();
                const QString key = stage.value("key").toString();
                const qint64 started = static_cast<qint64>(stage.value("started_at_ms").toDouble());
                const qint64 ended = static_cast<qint64>(stage.value("ended_at_ms").toDouble());
                QStringList measurements;
                const QString measurement = stage.value("measurement").toString();
                const QString result = stage.value("result_data").toString();
                if (!measurement.isEmpty() && measurement != QStringLiteral("{}")) measurements << measurement;
                if (!result.isEmpty() && result != QStringLiteral("{}")) measurements << result;
                QStringList notes;
                const QString fault = stage.value("failure_code").toString();
                if (!fault.isEmpty()) notes << fault;
                const QString note = stage.value("message").toString();
                if (!note.isEmpty()) notes << note;
                const QStringList cells{stageNames.value(key, key), statusText(stage.value("status").toString()), timeText(started), timeText(ended),
                    started > 0 && ended >= started ? QStringLiteral("%1 秒").arg((ended - started) / 1000.0, 0, 'f', 1) : QStringLiteral("—"),
                    measurements.isEmpty() ? QStringLiteral("未记录") : measurements.join(QStringLiteral(" · ")),
                    notes.isEmpty() ? QStringLiteral("—") : notes.join(QStringLiteral(" · "))};
                for (int column = 0; column < cells.size(); ++column) {
                    auto *item = new QTableWidgetItem(cells.at(column));
                    item->setToolTip(cells.at(column));
                    state.autoTestStages->setItem(row, column, item);
                }
            } });
        const auto refreshRuns = [this]
        {
            QMetaObject::invokeMethod(m_impl->worker, [worker = m_impl->worker, runId = m_impl->autoTestRuns->currentData().toString(), line = m_impl->recordLine->currentData().toString(), model = m_impl->recordModel->currentData().toString()]
                                      { worker->queryAutoTestRecords(runId, line, model); }, Qt::QueuedConnection);
        };
        connect(impl.recordLine, &QComboBox::currentIndexChanged, this, [this, refreshRuns](int)
                { const QSignalBlocker blocker(m_impl->recordModel); m_impl->recordModel->setCurrentIndex(0); refreshRuns(); });
        connect(impl.recordModel, &QComboBox::currentIndexChanged, this, [refreshRuns](int)
                { refreshRuns(); });
        connect(refreshRecords, &QPushButton::clicked, this, refreshRuns);
        connect(tabs, &QTabWidget::currentChanged, this, [tabs, recordsPage, refreshRuns](int index)
                { if (tabs->widget(index) == recordsPage) refreshRuns(); });
        connect(impl.autoTestRuns, &QComboBox::currentIndexChanged, this, [refreshRuns](int index)
                { if (index >= 0) refreshRuns(); });
        const auto switchDevice = [this](bool on)
        {
            if (!m_impl->selected)
                return;
            switch (m_impl->selected->device.kind)
            {
            case OverviewKind::Pump:
                m_impl->submit(4, on ? 1 : 0);
                break;
            case OverviewKind::AirValve:
                m_impl->submit(6, on ? 1 : 0);
                break;
            case OverviewKind::Bench:
                m_impl->submit(7, on ? 1 : 0);
                break;
            case OverviewKind::BallValve:
                m_impl->submit(1, on ? 1 : 2);
                break;
            default:
                break;
            }
        };
        connect(impl.open, &QPushButton::clicked, this, [switchDevice]
                { switchDevice(true); });
        connect(impl.close, &QPushButton::clicked, this, [switchDevice]
                { switchDevice(false); });
        connect(impl.apply, &QPushButton::clicked, this, [this]
                {
            if (!m_impl->selected) return;
            if (m_impl->selected->device.kind == OverviewKind::Pump) {
                const bool pressure = m_impl->selected->device.number == 2 && m_impl->pressureControl->isChecked();
                m_impl->submit(pressure ? 8 : 5, pressure ? m_impl->pressureTarget->value() : m_impl->setpoint->value());
            } else if (m_impl->selected->device.kind == OverviewKind::Regulator) {
                m_impl->submit(3, m_impl->setpoint->value());
            } });
        connect(impl.stop, &QPushButton::clicked, this, [this]
                { m_impl->submit(1, 0); });
        connect(impl.reset, &QPushButton::clicked, this, [this]
                { m_impl->submit(2, 0); });
        connect(impl.pressureControl, &QPushButton::clicked, this, [this](bool automatic)
                {
            if (!m_impl->selected || m_impl->selected->device.kind != OverviewKind::Pump ||
                m_impl->selected->device.number != 2) return;
            m_impl->pumpAutoDraft = automatic;
            m_impl->pressureDraftEdited = false;
            if (automatic && !m_impl->lastPumpAutomatic) {
                const QSignalBlocker blocker(m_impl->pressureTarget);
                m_impl->pressureTarget->setValue(0);
            }
            m_impl->refreshControls(); });
        connect(impl.pressureTarget, &QDoubleSpinBox::valueChanged, this, [this]
                { m_impl->pressureDraftEdited = true; m_impl->refreshControls(); });
        connect(confirmResult, &QPushButton::clicked, impl.worker, &OverviewWorker::confirmUncertain, Qt::QueuedConnection);
        auto *stale = new QTimer(this);
        connect(stale, &QTimer::timeout, this, [this]
                { if (!m_impl->data.isEmpty() && m_impl->received.isValid() && m_impl->received.elapsed() >= 2000) m_impl->updateImage({}, false); });
        stale->start(250);
        auto *valveAnimation = new QTimer(this);
        connect(valveAnimation, &QTimer::timeout, this, [this]
                { for (const auto &entry : m_impl->items) { auto *item = entry.second; if (item->moving) { item->motionPhase = (item->motionPhase + 30) % 360; item->update(); } } });
        valveAnimation->start(100);
        impl.updateImage({}, false);
        QTimer::singleShot(0, this, [view = impl.view]
                           { view->fitScene(); });
        impl.thread.start();
#ifndef WATERTEST_OVERVIEW_TEST
        QMetaObject::invokeMethod(impl.worker, [worker = impl.worker, plcAddress, bridgeDbNumber, databasePath]
                                  { worker->connectPlc(plcAddress, bridgeDbNumber, databasePath); }, Qt::QueuedConnection);
#endif
    }

#ifdef WATERTEST_OVERVIEW_TEST
    void PipelineOverview::testConnectionState(bool connected, const QString &message)
    {
        emit m_impl->worker->state(connected, message);
    }

    void PipelineOverview::testUpdateImage(const QByteArray &data, bool ready)
    {
        emit m_impl->worker->image(data, ready);
    }

    void PipelineOverview::testDeferredSnapshot()
    {
        emit m_impl->worker->snapshotDeferred();
    }

    QString PipelineOverview::testSensorDisplay(const std::string &key) const
    {
        const auto item = m_impl->items.find(key);
        return item == m_impl->items.end() ? QString() : item->second->reading + "|" + item->second->detail;
    }

    void PipelineOverview::testSetRecipe(const QString &model, double high, double low, double hold, double leak, const QString &line)
    {
        m_impl->recipeLine->setCurrentIndex(m_impl->recipeLine->findData(line));
        m_impl->dn25Recipes[{line, model}] = ProductRecipe{line, model, {high, low, hold, leak}};
        int index = m_impl->dn25Model->findData(model);
        if (index < 0)
        {
            m_impl->dn25Model->addItem(model, model);
            index = m_impl->dn25Model->count() - 1;
        }
        if (m_impl->dn25Model->currentIndex() == index)
            m_impl->dn25Model->setCurrentIndex(-1);
        m_impl->dn25Model->setCurrentIndex(index);
    }

    QStringList PipelineOverview::testRecipeFile(const QString &path)
    {
        QStringList result;
        for (const auto &entry : loadTestRecipes(path))
            result.push_back(QStringLiteral("%1/%2/%3").arg(entry.second.line, entry.second.model, QString::number(entry.second.values[0])));
        return result;
    }
#endif

    PipelineOverview::~PipelineOverview() = default;
}
