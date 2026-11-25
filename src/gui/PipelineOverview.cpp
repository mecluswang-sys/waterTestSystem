#include "gui/PipelineOverview.h"
#include "gui/OverviewWorker.h"
#include "OverviewData.h"
#include "ConfigManager.h"
#include <QByteArray>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QGraphicsObject>
#include <QGraphicsLineItem>
#include <QGraphicsScene>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QStyle>
#include <QSvgRenderer>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <functional>
#include <map>

namespace WaterTest
{

    namespace
    {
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
    }

    class OverviewItem : public QGraphicsObject
    {
    public:
        OverviewDevice device;
        QString reading = QStringLiteral("--");
        QString detail;
        QColor color = QColor("#6b7880");
        bool selected = false;
        bool moving = false;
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
        QRectF boundingRect() const override { return {-46, -76, 92, 150}; }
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
            painter->setFont(QFont("Microsoft YaHei UI", 11, QFont::DemiBold));
            painter->drawText(QRectF(-46, -73, 92, 26), Qt::AlignCenter, displayName());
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
            painter->setFont(QFont("Microsoft YaHei UI", 11, QFont::DemiBold));
            painter->drawText(QRectF(-46, 12, 92, 24), Qt::AlignCenter, reading);
            painter->setFont(QFont("Microsoft YaHei UI", 9));
            painter->drawText(QRectF(-46, 39, 92, 30), Qt::AlignHCenter | Qt::TextWordWrap, detail);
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
        std::array<QGraphicsLineItem *, 2> sharedSourceLines{};
        std::array<QGraphicsLineItem *, 3> commonFlowLines{};
        OverviewItem *selected = nullptr;
        QLabel *selection;
        QLabel *feedback;
        QLabel *permission;
        QLabel *result;
        QLabel *updated;
        QLabel *plcStatus;
        QString lastDiagnostic;
        QDoubleSpinBox *setpoint;
        QPushButton *open;
        QPushButton *close;
        QPushButton *stop;
        QPushButton *reset;
        QPushButton *apply;
        QByteArray data;
        bool ready = false;
        QElapsedTimer received;

        explicit Impl(PipelineOverview *widget) : owner(widget), worker(new OverviewWorker) {}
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
                for (auto *pipe : sharedSourceLines)
                    setPipeState(pipe, OverviewFlowState::Unknown, phase);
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
                const bool mappingValid = (raw[362] & (1u << index)) != 0;
                const auto displayState = !mappingValid ? OverviewFlowState::Unknown
                                          : running     ? OverviewFlowState::PathReady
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
            for (auto *pipe : sharedSourceLines)
                setPipeState(pipe, commonState, phase);
        }

        void title(const QString &text, double horizontal, double vertical, int filterGroup = 1)
        {
            auto *label = scene->addText(text, QFont("Microsoft YaHei UI", 14, QFont::DemiBold));
            label->setDefaultTextColor(QColor("#284c52"));
            label->setData(1, filterGroup);
            label->setPos(horizontal, vertical);
        }

        void draw()
        {
            scene->setBackgroundBrush(QColor("#f5f8f8"));
            const std::array<OverviewDevice, 4> first = {{{"S1", "S1", OverviewKind::BallValve, 1},
                                                          {"Pump1", "小泵", OverviewKind::Pump, 1},
                                                          {"P1", "P1", OverviewKind::Pressure, 1},
                                                          {"S2", "S2", OverviewKind::BallValve, 2}}};
            const std::array<OverviewDevice, 4> second = {{{"S3", "S3", OverviewKind::BallValve, 3},
                                                           {"Pump2", "大泵", OverviewKind::Pump, 2},
                                                           {"P2", "P2", OverviewKind::Pressure, 2},
                                                           {"S4", "S4", OverviewKind::BallValve, 4}}};
            add({"WaterSource", "共用水源", OverviewKind::Tank, 1}, 740, 190);
            for (int index = 0; index < 4; ++index)
            {
                add(first[index], 540 - index * 120, 110);
                add(second[index], 540 - index * 120, 270);
            }
            pumpFlowLines[0] = line(90, 110, 672, 110);
            pumpFlowLines[1] = line(90, 270, 672, 270);
            sharedSourceLines[0] = line(672, 110, 672, 270);
            sharedSourceLines[1] = line(672, 190, 694, 190);
            sharedPumpLine = line(90, 110, 90, 900);
            title(QStringLiteral("←"), 592, 82);
            title(QStringLiteral("←"), 592, 242);
            add({"P3", "P3", OverviewKind::Pressure, 3}, 170, 900);
            add({"S5", "S5", OverviewKind::BallValve, 5}, 325, 900);
            add({"T1", "T1", OverviewKind::Regulator, 1}, 485, 900);
            commonFlowLines[0] = line(90, 900, 250, 900);
            commonFlowLines[1] = line(250, 900, 400, 900);
            commonFlowLines[2] = line(400, 900, 570, 900);
            title(QStringLiteral("→"), 574, 912);
            const std::array<int, 3> rowBranches = {2, 1, 0};
            for (int row = 0; row < 3; ++row)
            {
                const int branch = rowBranches[row];
                const double vertical = 420 + row * 160;
                const int filterGroup = branch + 2;
                title(QString("DN%1").arg(std::array<int, 3>{25, 50, 100}[branch]), 20, vertical - 105, filterGroup);
                const auto devices = overviewBranch(branch);
                branchFlowLines[std::array<int, 3>{25, 50, 100}[branch]] = line(90, vertical, 1290, vertical, filterGroup);
                for (std::size_t index = 0; index < devices.size(); ++index)
                    add(devices[index], 180 + index * 78, vertical, filterGroup);
                auto *junction = scene->addEllipse(82, vertical - 8, 16, 16,
                                                   QPen(QColor("#4d8995"), 2), QBrush(QColor("#d9ecee")));
                junction->setData(1, filterGroup);
                junction->setZValue(1);
                title(QStringLiteral("→"), 1294, vertical + 12, filterGroup);
            }
            scene->setSceneRect(0, 0, 1340, 1040);
        }

        void updateImage(const QByteArray &bytes, bool commandReady)
        {
            data = bytes;
            ready = commandReady;
            if (!data.isEmpty())
                received.restart();
            updated->setText(data.isEmpty() ? QStringLiteral("数据无效") : QDateTime::currentDateTime().toString("HH:mm:ss"));
            const auto *raw = reinterpret_cast<const unsigned char *>(data.constData());
            for (auto &entry : items)
            {
                auto *item = entry.second;
                const auto &device = item->device;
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
                        if (raw[362] != 0)
                        {
                            // Buffer[362] bit0=泵1，bit1=泵2；只显示当前设备已确认的映射。
                            if ((raw[362] & (1 << pumpIndex)) != 0)
                            {
                                const quint8 stateBits = raw[352 + pumpIndex];
                                const bool running = (stateBits & 0x01u) != 0;
                                const float frequency = overviewReal(raw + 354 + pumpIndex * 4);
                                if (std::isfinite(frequency) && frequency >= 0.0f && frequency <= 50.0f)
                                {
                                    item->reading = QString::number(frequency, 'f', 1) + QStringLiteral(" Hz");
                                    item->color = running ? QColor("#16845b") : QColor("#84939a");
                                }
                                item->detail = running ? QStringLiteral("运行") : QStringLiteral("停止");
                            }
                            else
                            {
                                item->detail = QStringLiteral("泵 I/O 映射未确认");
                            }
                            if (item->symbol && item->symbol->isValid() && (raw[362] & (1 << pumpIndex)) != 0)
                                item->symbol->load((raw[352 + pumpIndex] & 0x01u)
                                                       ? QStringLiteral(":/hmi/pump-open.svg")
                                                       : QStringLiteral(":/hmi/pump-close.svg"));
                        }
                        else
                        {
                            item->detail = QStringLiteral("泵 I/O 映射未确认");
                        }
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
            if (!selected)
            {
                for (auto *button : {open, close, stop, reset, apply})
                    button->setEnabled(false);
                setpoint->setEnabled(false);
                return;
            }
            const auto &device = selected->device;
            selection->setText(selected->displayName());
            feedback->setText(selected->reading + "\n" + selected->detail);
            const int group = overviewGroup(device.kind, device.number);
            const auto *raw = reinterpret_cast<const unsigned char *>(data.constData());
            const bool pump = device.kind == OverviewKind::Pump;
            const bool snapshotFresh = data.size() == OverviewBufferSize && received.isValid() &&
                                       received.elapsed() < 2000;
            const bool pumpMappingValid = !pump || (snapshotFresh &&
                                                    (raw[362] & (1 << (device.number - 1))) != 0);
            const bool permitGranted = snapshotFresh && group >= 0 &&
                                       (static_cast<unsigned char>(data[2]) & (1 << group));
            const bool requestIdle = snapshotFresh && raw[405] == 0 &&
                                     overviewUInt(raw + 392, 4) == overviewUInt(raw + 400, 4);
            const bool available = group >= 0 && pumpMappingValid && snapshotFresh &&
                                   ready && permitGranted && requestIdle;
            setpoint->setEnabled((available && (device.kind == OverviewKind::Regulator || pump)) ||
                                 setpoint->hasFocus());
            if (!snapshotFresh)
                permission->setText(QStringLiteral("PLC 快照无效或已超时，控制已禁用"));
            else if (!pumpMappingValid)
                permission->setText(QStringLiteral("泵 I/O 映射未确认，泵控制已禁用"));
            else if (group < 0)
                permission->setText(QStringLiteral("只读设备"));
            else if (!permitGranted)
                permission->setText(QStringLiteral("PLC 未授予该分区 PC 控制权（PcPermit[%1]=0）").arg(group));
            else if (!requestIdle || !ready)
                permission->setText(QStringLiteral("PLC 请求处理中或结果待确认，暂不可操作"));
            else
                permission->setText(QStringLiteral("PLC 已授权 PC 手动操作"));
            const bool ball = device.kind == OverviewKind::BallValve;
            const bool air = device.kind == OverviewKind::AirValve;
            open->setVisible(ball || air || pump);
            close->setVisible(ball || air || pump);
            open->setText(pump ? QStringLiteral("启动") : QStringLiteral("打开"));
            close->setText(pump ? QStringLiteral("停止") : QStringLiteral("关闭"));
            stop->setVisible(ball);
            reset->setVisible(ball);
            apply->setVisible(device.kind == OverviewKind::Regulator || pump);
            apply->setText(pump ? QStringLiteral("设定频率") : QStringLiteral("应用开度"));
            setpoint->setVisible(device.kind == OverviewKind::Regulator || pump);
            const bool moving = available && ball && raw[336 + device.number - 1] != 0;
            open->setEnabled(available && (ball ? !moving : air || pump));
            close->setEnabled(available && (ball ? !moving : air || pump));
            reset->setEnabled(available && ball && !moving);
            stop->setEnabled(available && ball);
            apply->setEnabled(available && !ball && !air);
        }

        void submit(int operation, double value)
        {
            refreshControls();
            if (!selected || !ready || !received.isValid() || received.elapsed() >= 2000)
                return;
            const auto device = selected->device;
            ready = false;
            refreshControls();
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
        auto *layout = new QVBoxLayout(this);
        auto *toolbar = new QHBoxLayout;
        auto *heading = new QLabel(QStringLiteral("实际管路总览"));
        heading->setFont(QFont("Microsoft YaHei UI", 16, QFont::DemiBold));
        toolbar->addWidget(heading);
        toolbar->addStretch();
        auto *filter = new QComboBox;
        filter->addItems({QStringLiteral("全部管路"), QStringLiteral("供水总管"), "DN25", "DN50", "DN100"});
        toolbar->addWidget(filter);
        auto *fit = new QPushButton;
        fit->setIcon(style()->standardIcon(QStyle::SP_TitleBarMaxButton));
        fit->setToolTip(QStringLiteral("适应画布"));
        toolbar->addWidget(fit);
        auto *actual = new QPushButton("1:1");
        actual->setToolTip(QStringLiteral("原始尺寸，可滚动查看"));
        toolbar->addWidget(actual);
        auto *flowLegend = new QLabel(QStringLiteral("管线：绿=实测有流  蓝=泵送通路就绪  灰=无流/未知  红=故障"));
        toolbar->addWidget(flowLegend);
        impl.updated = new QLabel(QStringLiteral("未采集"));
        toolbar->addWidget(impl.updated);
        layout->addLayout(toolbar);
        impl.plcStatus = new QLabel(QStringLiteral("PLC 状态：等待连接"));
        impl.plcStatus->setObjectName("overviewPlcStatus");
        impl.plcStatus->setWordWrap(true);
        impl.plcStatus->setStyleSheet("QLabel#overviewPlcStatus { padding: 5px 8px; background: #e8eeee; color: #344b50; }");
        layout->addWidget(impl.plcStatus);
        auto *body = new QHBoxLayout;
        impl.scene = new QGraphicsScene(this);
        impl.view = new OverviewView(impl.scene);
        impl.view->setFrameShape(QFrame::NoFrame);
        impl.view->setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        impl.view->setDragMode(QGraphicsView::NoDrag);
        impl.draw();
        impl.view->focusRect = impl.scene->sceneRect();
        body->addWidget(impl.view, 1);
        auto *rightPane = new QWidget;
        rightPane->setObjectName("overviewRightPane");
        rightPane->setFixedWidth(292);
        auto *rightPaneLayout = new QVBoxLayout(rightPane);
        rightPaneLayout->setContentsMargins(0, 0, 0, 0);
        rightPaneLayout->setSpacing(2);
        auto *sideToggleRow = new QHBoxLayout;
        sideToggleRow->addStretch();
        auto *sideToggle = new QToolButton;
        sideToggle->setObjectName("overviewSidebarToggle");
        sideToggle->setArrowType(Qt::RightArrow);
        sideToggle->setToolTip(QStringLiteral("收起右侧操作栏"));
        sideToggle->setAccessibleName(QStringLiteral("收起右侧操作栏"));
        sideToggleRow->addWidget(sideToggle);
        rightPaneLayout->addLayout(sideToggleRow);
        auto *sidebar = new QWidget;
        sidebar->setObjectName("deviceSidebar");
        sidebar->setFixedWidth(280);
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
        auto *side = new QVBoxLayout(sidebar);
        side->setContentsMargins(10, 4, 2, 4);
        auto &config = ConfigManager::getInstance();
        const QString plcAddress = QString::fromStdString(config.getString("plc.ip", "192.168.33.1"));
        const int bridgeDbNumber = config.getInt("overview.db_number", 0);
        const QString databasePath = QString::fromStdString(config.getString("overview.database_path", "data/system.db"));
        impl.selection = new QLabel(QStringLiteral("设备详情"));
        impl.selection->setFont(QFont("Microsoft YaHei UI", 18, QFont::DemiBold));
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
        for (auto *button : {impl.open, impl.close, impl.stop, impl.reset, impl.apply})
        {
            side->addWidget(button);
            button->hide();
        }
        impl.setpoint->hide();
        side->addSpacing(18);
        impl.result = new QLabel(QStringLiteral("尚无操作请求"));
        impl.result->setWordWrap(true);
        side->addWidget(impl.result);
        auto *confirmResult = new QPushButton(QStringLiteral("已核对现场状态"));
        confirmResult->setObjectName("confirmUncertainResult");
        confirmResult->hide();
        side->addWidget(confirmResult);
        side->addStretch();
        auto *notice = new QLabel(QStringLiteral("小泵：AO2 / Q0.0 / I0.0\n大泵：AO1 / Q0.1 / I0.1"));
        notice->setWordWrap(true);
        side->addWidget(notice);
        rightPaneLayout->addWidget(sidebar, 1);
        body->addWidget(rightPane);
        layout->addLayout(body, 1);
        impl.worker->moveToThread(&impl.thread);
        connect(&impl.thread, &QThread::finished, impl.worker, &QObject::deleteLater);
        connect(impl.worker, &OverviewWorker::image, this, [this](const QByteArray &data, bool ready)
                { m_impl->updateImage(data, ready); });
        connect(impl.worker, &OverviewWorker::state, this, [this](bool connected, const QString &message)
                {
                const bool routine = message == QStringLiteral("正在连接 PLC…") ||
                         message == QStringLiteral("已连接，等待有效快照") ||
                                         message == QStringLiteral("在线 / PC 独立请求接口 v1") ||
                                         message.startsWith(QStringLiteral("已读到有效快照（序号"));
                if (!routine)
                m_impl->lastDiagnostic = message;
                const QString status = connected ? QStringLiteral("PLC 在线") : QStringLiteral("PLC 未连接");
                const QString diagnostic = m_impl->lastDiagnostic.isEmpty()
                               ? QString()
                               : QStringLiteral("\n最近诊断：%1").arg(m_impl->lastDiagnostic);
                m_impl->plcStatus->setText(status + diagnostic);
                m_impl->plcStatus->setStyleSheet(connected
                                 ? "QLabel#overviewPlcStatus { padding: 5px 8px; background: #e8eeee; color: #344b50; }"
                                 : "QLabel#overviewPlcStatus { padding: 5px 8px; background: #f7e7e4; color: #8c3028; }"); });
        connect(impl.worker, &OverviewWorker::result, impl.result, &QLabel::setText);
        connect(impl.worker, &OverviewWorker::uncertainChanged, confirmResult, &QPushButton::setVisible);
        impl.thread.start();
        QMetaObject::invokeMethod(m_impl->worker, [this, plcAddress, bridgeDbNumber, databasePath]
                                  { m_impl->worker->connectPlc(plcAddress, bridgeDbNumber, databasePath); }, Qt::QueuedConnection);
        connect(confirmResult, &QPushButton::clicked, this, [this]
                { QMetaObject::invokeMethod(m_impl->worker, [this]
                                            { m_impl->worker->confirmUncertain(); }, Qt::QueuedConnection); });
        connect(impl.open, &QPushButton::clicked, this, [this]
                {
        if (m_impl->selected && m_impl->selected->device.kind == OverviewKind::Pump)
            m_impl->submit(4, 1);
        else if (m_impl->selected && m_impl->selected->device.kind == OverviewKind::AirValve)
            m_impl->submit(6, 1);
         else m_impl->submit(1, 1); });
        connect(impl.close, &QPushButton::clicked, this, [this]
                {
        if (m_impl->selected && m_impl->selected->device.kind == OverviewKind::Pump)
            m_impl->submit(4, 0);
        else if (m_impl->selected && m_impl->selected->device.kind == OverviewKind::AirValve)
            m_impl->submit(6, 0);
         else m_impl->submit(1, 2); });
        connect(impl.stop, &QPushButton::clicked, this, [this]
                { m_impl->submit(1, 0); });
        connect(impl.reset, &QPushButton::clicked, this, [this]
                { m_impl->submit(2, 0); });
        connect(impl.apply, &QPushButton::clicked, this, [this]
                {
        if (m_impl->selected && m_impl->selected->device.kind == OverviewKind::Pump)
            m_impl->submit(5, m_impl->setpoint->value());
        else m_impl->submit(3, m_impl->setpoint->value()); });
        connect(filter, &QComboBox::currentIndexChanged, this, [this](int index)
                {
        auto *view = m_impl->view;
        const int row = index == 2 ? 2 : index == 3 ? 1 : 0;
        view->focusRect = index == 0 ? m_impl->scene->sceneRect() :
            index == 1 ? QRectF(0, 0, 720, 1000) :
            QRectF(0, 300 + row * 160, 1340, 240);
        for (auto *item : m_impl->scene->items())
            item->setVisible(index == 0 || item->data(1).toInt() == index);
        view->setSceneRect(view->focusRect);
        view->fit = true; view->fitScene(); });
        connect(fit, &QPushButton::clicked, this, [this]
                { m_impl->view->fit = true; m_impl->view->fitScene(); });
        connect(actual, &QPushButton::clicked, this, [this]
                { m_impl->view->fit = false; m_impl->view->resetTransform(); });
        connect(sideToggle, &QToolButton::clicked, this, [rightPane, sidebar, sideToggle, view = impl.view]
                {
        const bool collapsing = sidebar->isVisible();
        sidebar->setVisible(!collapsing);
        rightPane->setFixedWidth(collapsing ? 34 : 292);
        sideToggle->setArrowType(collapsing ? Qt::LeftArrow : Qt::RightArrow);
        const QString description = collapsing ? QStringLiteral("展开右侧操作栏") : QStringLiteral("收起右侧操作栏");
        sideToggle->setToolTip(description);
        sideToggle->setAccessibleName(description);
        view->fitScene(); });
        auto *stale = new QTimer(this);
        connect(stale, &QTimer::timeout, this, [this]
                {
        if (m_impl->received.isValid() && m_impl->received.elapsed() > 2000 && !m_impl->data.isEmpty()) m_impl->updateImage({}, false); });
        stale->start(250);
        auto *flowAnimation = new QTimer(this);
        flowAnimation->setInterval(100);
        connect(flowAnimation, &QTimer::timeout, this, [this, phase = 0]() mutable
                {
        phase = (phase + 1) % 20;
        for (auto &entry : m_impl->items) {
            auto *item = entry.second;
            if (item->moving) {
                item->motionPhase = (item->motionPhase + 30) % 360;
                item->update();
            }
        }
        const bool valid = m_impl->data.size() == OverviewBufferSize;
        const auto *raw = reinterpret_cast<const unsigned char *>(m_impl->data.constData());
        m_impl->updatePipeStates(raw, valid, phase); });
        flowAnimation->start();
        impl.updateImage({}, false);
        QTimer::singleShot(0, this, [this]
                           { m_impl->view->fitScene(); });
    }

#ifdef WATERTEST_OVERVIEW_TEST
    void PipelineOverview::testUpdateImage(const QByteArray &data, bool ready)
    {
        m_impl->updateImage(data, ready);
    }
#endif

    PipelineOverview::~PipelineOverview() = default;
}
