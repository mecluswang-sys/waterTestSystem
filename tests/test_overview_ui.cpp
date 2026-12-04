#include "gui/PipelineOverview.h"
#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QEventLoop>
#include <QDir>
#include <QGraphicsScene>
#include <QGraphicsItem>
#include <QGraphicsEllipseItem>
#include <QGraphicsLineItem>
#include <QGraphicsRectItem>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsView>
#include <QImage>
#include <QImageWriter>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <iostream>

class ButtonStateObserver : public QObject
{
public:
    int changes = 0;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::EnabledChange || event->type() == QEvent::Show || event->type() == QEvent::Hide)
            ++changes;
        return QObject::eventFilter(watched, event);
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setStyle("Fusion");
    WaterTest::PipelineOverview panel;
    panel.resize(1600, 1000);
    panel.show();
    QTimer::singleShot(150, &app, [&]
                       {
        bool valid = true;
        {
            QByteArray snapshot(512, '\0');
            snapshot[362] = 2;
            snapshot[371] = 1;
            snapshot[376] = 1;
            snapshot[378] = '\x42';
            snapshot[240] = '\x42';
            snapshot[241] = '\x2c';
            snapshot[248] = 1;
            auto checkStatus = [&](const QString &expected) {
                panel.testUpdateImage(snapshot, false);
                const auto display = panel.testSensorDisplay("Pump2");
                return display.contains(expected) && !display.contains("Hz");
            };
            bool statusOk = checkStatus(QStringLiteral("T1 PID状态未提供"));
            snapshot[382] = 1;
            statusOk &= checkStatus(QStringLiteral("T1 PID待机"));
            snapshot[382] = 2;
            statusOk &= checkStatus(QStringLiteral("T1 PID调节中"));
            snapshot[382] = 3;
            statusOk &= checkStatus(QStringLiteral("T1 已锁定：保持 43.0%"));
            snapshot[248] = 0;
            statusOk &= checkStatus(QStringLiteral("T1 已锁定：给定无效"));
            std::cout << (statusOk ? "PASS" : "FAIL") << ": T1 pressure PID display\n";
            valid = statusOk;
            panel.testUpdateImage({}, false);
        }
        auto save = [&](const QString &name) {
            app.processEvents();
            const QImage image = panel.grab().toImage();
            const QString path = QDir(QCoreApplication::applicationDirPath()).filePath(name);
            QImageWriter writer(path, "bmp");
            const bool saved = writer.write(image);
            std::cout << path.toStdString() << " saved=" << saved << " size=" << image.width() << "x" << image.height()
                      << " error=" << writer.errorString().toStdString() << "\n";
            valid = valid && !image.isNull() && saved;
            int different = 0;
            const QColor first = image.pixelColor(0, 0);
            for (int vertical = 0; vertical < image.height(); vertical += 10)
                for (int horizontal = 0; horizontal < image.width(); horizontal += 10)
                    if (image.pixelColor(horizontal, vertical) != first) ++different;
            valid = valid && different > 100;
        };
        save("overview-desktop.bmp");
        auto *filter = panel.findChild<QComboBox *>();
        valid = valid && filter;
        valid = valid && panel.findChildren<QSpinBox *>().isEmpty();
        for (auto *button : panel.findChildren<QPushButton *>())
            valid = valid && button->text() != QStringLiteral("连接") && button->text() != QStringLiteral("断开");
        auto *confirmResult = panel.findChild<QPushButton *>("confirmUncertainResult");
        valid = valid && confirmResult && !confirmResult->isVisible();
        for (auto *label : panel.findChildren<QLabel *>())
            valid = valid && label->text() != QStringLiteral("PLC IP") &&
                label->text() != QStringLiteral("PC 桥接 DB") &&
                !label->text().contains(QStringLiteral("历史保存")) &&
                !label->text().contains(QStringLiteral("正在连接")) &&
                !label->text().contains(QStringLiteral("在线 / PC 独立请求接口"));
        auto *view = panel.findChild<QGraphicsView *>();
        auto *verticalDivider = panel.findChild<QFrame *>("overviewVerticalDivider");
        auto *horizontalDivider = panel.findChild<QFrame *>("overviewHorizontalDivider");
        auto *deviceControls = panel.findChild<QWidget *>("overviewDeviceControls");
        auto *automationPanel = panel.findChild<QWidget *>("overviewAutomationPanel");
        valid = valid && verticalDivider && verticalDivider->width() == 2 &&
            horizontalDivider && horizontalDivider->height() == 2 &&
            deviceControls && automationPanel && deviceControls->isVisible() && automationPanel->isVisible() &&
            deviceControls->geometry().bottom() < automationPanel->geometry().top();
        auto *deviceOpen = panel.findChild<QPushButton *>("deviceOpenButton");
        auto *deviceClose = panel.findChild<QPushButton *>("deviceCloseButton");
        auto *deviceStop = panel.findChild<QPushButton *>("deviceStopButton");
        auto *deviceReset = panel.findChild<QPushButton *>("deviceResetButton");
        valid = valid && deviceOpen && deviceClose && deviceStop && deviceReset &&
            !deviceOpen->isEnabled() && !deviceClose->isEnabled() &&
            !deviceStop->isEnabled() && !deviceReset->isEnabled();
        {
            QByteArray snapshot(512, '\0');
            snapshot[16] = '\x3f';
            snapshot[17] = '\x80';
            snapshot[20] = 1;
            panel.testUpdateImage(snapshot, false);
            valid = valid && panel.testSensorDisplay("P1").startsWith("1.000|");
            snapshot[20] = 0;
            snapshot[21] = 2;
            panel.testUpdateImage(snapshot, false);
            valid = valid && panel.testSensorDisplay("P1").contains(QStringLiteral("1.000|kgf/cm² / 上次数值，采集无效"));
            QEventLoop delay;
            QTimer::singleShot(1600, &delay, &QEventLoop::quit);
            delay.exec();
            panel.testUpdateImage(snapshot, false);
            valid = valid && panel.testSensorDisplay("P1").startsWith("--|");
            snapshot[20] = 1;
            snapshot[21] = 0;
            panel.testUpdateImage(snapshot, false);
            snapshot[20] = 0;
            snapshot[21] = 3;
            panel.testUpdateImage(snapshot, false);
            valid = valid && panel.testSensorDisplay("P1").startsWith("--|");
            snapshot[20] = 1;
            snapshot[21] = 0;
            panel.testUpdateImage(snapshot, false);
            panel.testUpdateImage({}, false);
            panel.testUpdateImage(QByteArray(512, '\0'), false);
            valid = valid && panel.testSensorDisplay("P1").startsWith("--|");
        }
        if (view) {
            QGraphicsLineItem *smallPumpPipe = nullptr;
            QGraphicsLineItem *largePumpPipe = nullptr;
            QGraphicsLineItem *sharedPumpPipe = nullptr;
            QGraphicsLineItem *commonPipe = nullptr;
            QGraphicsLineItem *branchPipes[3] = {};
            for (auto *item : view->scene()->items()) {
                auto *pipe = qgraphicsitem_cast<QGraphicsLineItem *>(item);
                if (!pipe) continue;
                if (pipe->line() == QLineF(90, 270, 1190, 270)) smallPumpPipe = pipe;
                if (pipe->line() == QLineF(90, 110, 790, 110)) largePumpPipe = pipe;
                if (pipe->line() == QLineF(90, 110, 90, 900)) sharedPumpPipe = pipe;
                if (pipe->line() == QLineF(250, 900, 400, 900)) commonPipe = pipe;
                if (pipe->line() == QLineF(90, 740, 1590, 740)) branchPipes[0] = pipe;
                if (pipe->line() == QLineF(90, 580, 1590, 580)) branchPipes[1] = pipe;
                if (pipe->line() == QLineF(90, 420, 1590, 420)) branchPipes[2] = pipe;
            }
            valid = valid && smallPumpPipe && largePumpPipe && sharedPumpPipe && commonPipe &&
                branchPipes[0] && branchPipes[1] && branchPipes[2];
            if (smallPumpPipe && largePumpPipe && sharedPumpPipe && commonPipe &&
                branchPipes[0] && branchPipes[1] && branchPipes[2]) {
                QByteArray snapshot(512, '\0');
                snapshot[362] = 3;
                snapshot[352] = 1;
                panel.testUpdateImage(snapshot, false);
                valid = valid && smallPumpPipe->pen().color() == QColor("#247b9b") &&
                    largePumpPipe->pen().color() == QColor("#84939a") &&
                    sharedPumpPipe->pen().color() == QColor("#247b9b") &&
                    commonPipe->pen().color() == QColor("#247b9b");
                snapshot[352] = 0;
                snapshot[353] = 1;
                panel.testUpdateImage(snapshot, false);
                valid = valid && smallPumpPipe->pen().color() == QColor("#84939a") &&
                    largePumpPipe->pen().color() == QColor("#247b9b") &&
                    sharedPumpPipe->pen().color() == QColor("#247b9b") &&
                    commonPipe->pen().color() == QColor("#247b9b");
                snapshot[353] = 0;
                panel.testUpdateImage(snapshot, false);
                valid = valid && sharedPumpPipe->pen().color() != QColor("#247b9b") &&
                    commonPipe->pen().color() != QColor("#247b9b");
                snapshot[352] = 1;
                for (int valve = 6; valve <= 15; ++valve)
                    snapshot[208 + (valve - 1) * 2] = 3;
                panel.testUpdateImage(snapshot, false);
                for (auto *pipe : branchPipes)
                    valid = valid && pipe->pen().color() == QColor("#247b9b");
                snapshot[208 + (9 - 1) * 2] = 2;
                panel.testUpdateImage(snapshot, false);
                valid = valid && branchPipes[0]->pen().color() == QColor("#247b9b") &&
                    branchPipes[1]->pen().color() != QColor("#247b9b") &&
                    branchPipes[2]->pen().color() == QColor("#247b9b");
                snapshot[208 + (9 - 1) * 2] = 3;
                snapshot[184] = '\x3f';
                snapshot[185] = '\0';
                snapshot[186] = '\0';
                snapshot[187] = '\0';
                snapshot[188] = 1;
                panel.testUpdateImage(snapshot, false);
                valid = valid && branchPipes[0]->pen().color() == QColor("#16845b") &&
                    branchPipes[1]->pen().color() == QColor("#247b9b") &&
                    branchPipes[2]->pen().color() == QColor("#247b9b");
                panel.testUpdateImage({}, false);
            }
            QGraphicsItem *valve = nullptr;
            for (auto *item : view->scene()->items())
                if (item->data(0).toString() == "S1") valve = item;
            valid = valid && valve;
            if (valve) {
                auto captureValve = [&]() {
                    QImage image(184, 300, QImage::Format_ARGB32_Premultiplied);
                    image.fill(Qt::transparent);
                    QPainter painter(&image);
                    view->scene()->render(&painter, QRectF(0, 0, 184, 300),
                                          valve->sceneBoundingRect());
                    return image;
                };
                QByteArray snapshot(512, '\0');
                snapshot[208] = 2;
                panel.testUpdateImage(snapshot, false);
                const QImage stopped = captureValve();
                snapshot[336] = 1;
                panel.testUpdateImage(snapshot, false);
                const QImage moving = captureValve();
                QEventLoop delay;
                QTimer::singleShot(150, &delay, &QEventLoop::quit);
                delay.exec();
                const QImage movingNext = captureValve();
                valid = valid && stopped != moving && moving != movingNext;
                snapshot[209] = 1;
                panel.testUpdateImage(snapshot, false);
                const QImage faultBusy = captureValve();
                snapshot[336] = 0;
                panel.testUpdateImage(snapshot, false);
                valid = valid && faultBusy == captureValve();
                panel.testUpdateImage({}, false);
            }
        }
        valid = valid && view && view->verticalScrollBar()->value() == view->verticalScrollBar()->minimum() &&
            view->verticalScrollBar()->maximum() == view->verticalScrollBar()->minimum() &&
            view->horizontalScrollBar()->maximum() == view->horizontalScrollBar()->minimum();
        if (view) {
            QMap<QString, QPointF> positions;
            QSet<int> pipeNumbers;
            QSet<QString> internalBallKeys;
            QSet<QString> airValveKeys;
            for (auto *item : view->scene()->items())
            {
                const QString key = item->data(0).toString();
                if (!key.isEmpty()) positions.insert(key, item->pos());
                if (key == "Pump1") valid = valid && item->toolTip() == QStringLiteral("小泵");
                if (key == "Pump2") valid = valid && item->toolTip() == QStringLiteral("大泵");
                if (key.startsWith('S'))
                {
                    internalBallKeys.insert(key);
                    valid = valid && item->toolTip() == QStringLiteral("阀%1").arg(key.mid(1));
                }
                else if (key.startsWith('A'))
                {
                    airValveKeys.insert(key);
                    valid = valid && item->toolTip() == QStringLiteral("气路电磁阀%1").arg(key.mid(1));
                }
                else if (key.size() > 1 && key.at(0) == 'P' && key.mid(1).toInt() > 0)
                    valid = valid && item->toolTip() == QStringLiteral("压感%1").arg(key.mid(1));
                else if (key.startsWith("TEMP"))
                    valid = valid && item->toolTip() == QStringLiteral("温感%1").arg(key.mid(4));
                else if (key.startsWith("FLOW"))
                    valid = valid && item->toolTip() == QStringLiteral("流量计%1").arg(key.mid(4));
                auto *badge = qgraphicsitem_cast<QGraphicsRectItem *>(item);
                if (badge && badge->data(0).toString().startsWith("pipe-number-"))
                {
                    const int pipeNumber = badge->data(0).toString().section('-', 2).toInt();
                    pipeNumbers.insert(pipeNumber);
                }
            }
            valid = valid && internalBallKeys.size() == 15 &&
                airValveKeys == QSet<QString>({"A1", "A2", "A3"}) &&
                !positions.contains("WaterSource") && !positions.contains("Tank1") && !positions.contains("Tank2") &&
                positions.value("S4") == QPointF(420, 110) && positions.value("P2") == QPointF(520, 110) &&
                positions.value("S3") == QPointF(620, 110) && positions.value("Pump2") == QPointF(740, 110) &&
                positions.value("S2") == QPointF(310, 270) && positions.value("P1") == QPointF(830, 270) &&
                positions.value("S1") == QPointF(950, 270) && positions.value("Pump1") == QPointF(1140, 270) &&
                positions["P3"].y() == positions["S5"].y() && positions["S5"].y() == positions["T1"].y() &&
                positions["P3"].x() < positions["S5"].x() && positions["S5"].x() < positions["T1"].x() &&
                positions["S12"].y() < positions["S9"].y() && positions["S9"].y() < positions["S6"].y() &&
                positions["P3"].y() == 900 && positions["S5"].y() == 900 && positions["T1"].y() == 900 &&
                positions["P3"].x() == 170 && positions["S5"].x() == 325 && positions["T1"].x() == 485 &&
                positions["S12"].y() == 420 && positions["S9"].y() == 580 && positions["S6"].y() == 740 &&
                positions["P14"].x() - positions["S12"].x() == 104 &&
                positions["S15"].x() > 900 && positions["S8"].x() > 900 && positions["S11"].x() > 900;
            const QRectF sceneRect = view->scene()->sceneRect();
            valid = valid && sceneRect.bottom() - (positions["T1"].y() + 76) >= 60;
            valid = valid && pipeNumbers.isEmpty();
            if (view) {
                int branchTaps = 0;
                int branchPipes = 0;
                bool downPipeConnected = false;
                int lowerPipeSegments = 0;
                for (auto *item : view->scene()->items()) {
                    auto *junction = qgraphicsitem_cast<QGraphicsEllipseItem *>(item);
                    if (junction) {
                        const QPointF center = junction->rect().center();
                        if (qFuzzyCompare(center.x(), 90.0) &&
                            (qFuzzyCompare(center.y(), 420.0) || qFuzzyCompare(center.y(), 580.0) || qFuzzyCompare(center.y(), 740.0))) ++branchTaps;
                    }
                    auto *pipe = qgraphicsitem_cast<QGraphicsLineItem *>(item);
                    if (pipe) {
                        const QLineF segment = pipe->line();
                        if (qFuzzyCompare(segment.x1(), 90.0) && qFuzzyCompare(segment.x2(), 90.0) &&
                            qFuzzyCompare(segment.y1(), 110.0) && qFuzzyCompare(segment.y2(), 900.0)) downPipeConnected = true;
                        if (qFuzzyCompare(segment.y1(), 900.0) && qFuzzyCompare(segment.y2(), 900.0) &&
                            ((qFuzzyCompare(segment.x1(), 90.0) && qFuzzyCompare(segment.x2(), 250.0)) ||
                             (qFuzzyCompare(segment.x1(), 250.0) && qFuzzyCompare(segment.x2(), 400.0)) ||
                             (qFuzzyCompare(segment.x1(), 400.0) && qFuzzyCompare(segment.x2(), 570.0)))) ++lowerPipeSegments;
                        if (qFuzzyCompare(segment.y1(), segment.y2()) && qFuzzyCompare(segment.x1(), 90.0) && qFuzzyCompare(segment.x2(), 1590.0) &&
                            (qFuzzyCompare(segment.y1(), 420.0) || qFuzzyCompare(segment.y1(), 580.0) || qFuzzyCompare(segment.y1(), 740.0))) ++branchPipes;
                        valid = valid && !(qFuzzyCompare(segment.y1(), segment.y2()) && qFuzzyCompare(segment.x1(), 90.0) && qFuzzyCompare(segment.x2(), 1590.0) &&
                            (qFuzzyCompare(segment.y1(), 860.0) || qFuzzyCompare(segment.y1(), 1020.0) || qFuzzyCompare(segment.y1(), 1180.0)));
                    }
                }
                valid = valid && branchTaps == 3 && branchPipes == 3 && downPipeConnected && lowerPipeSegments == 3;
            }
        }
        if (filter) filter->setCurrentIndex(2);
        if (view) {
            int devices = 0;
            QSet<int> visiblePipeNumbers;
            QSet<QString> visibleDeviceKeys;
            for (auto *item : view->scene()->items()) {
                if (item->isVisible() && !item->toolTip().isEmpty()) {
                    ++devices;
                    visibleDeviceKeys.insert(item->data(0).toString());
                }
                auto *badge = qgraphicsitem_cast<QGraphicsRectItem *>(item);
                if (badge && item->isVisible() && badge->data(0).toString().startsWith("pipe-number-")) {
                    visiblePipeNumbers.insert(badge->data(0).toString().section('-', 2).toInt());
                }
                if (item->data(0).toString() == "S6") {
                    QGraphicsSceneMouseEvent event(QEvent::GraphicsSceneMousePress);
                    event.setButton(Qt::LeftButton);
                    view->scene()->sendEvent(item, &event);
                }
            }
            valid = valid && devices == 14 && visiblePipeNumbers.isEmpty() &&
                visibleDeviceKeys.contains("DN25") && !visibleDeviceKeys.contains("P3") &&
                !visibleDeviceKeys.contains("S5") && !visibleDeviceKeys.contains("T1") &&
                filter->currentText() == QStringLiteral("DN25");
        }
        save("overview-dn25.bmp");
        if (filter) filter->setCurrentIndex(0);
        if (view) {
            for (auto *item : view->scene()->items()) {
                if (item->data(0).toString() == "DN25") {
                    QGraphicsSceneMouseEvent event(QEvent::GraphicsSceneMousePress);
                    event.setButton(Qt::LeftButton);
                    view->scene()->sendEvent(item, &event);
                }
            }
            valid = valid && deviceOpen->isVisible() && deviceClose->isVisible() &&
                deviceOpen->text() == QStringLiteral("打开") && deviceClose->text() == QStringLiteral("关闭") &&
                !deviceOpen->isEnabled() && !deviceClose->isEnabled();
            if (deviceOpen && deviceClose) {
                QByteArray snapshot(512, '\0');
                snapshot[2] = 2;
                panel.testUpdateImage(snapshot, true);
                valid = valid && !deviceOpen->isEnabled() && !deviceClose->isEnabled();
                snapshot[366] = static_cast<char>(0xD1);
                panel.testUpdateImage(snapshot, true);
                valid = valid && deviceOpen->isEnabled() && deviceClose->isEnabled();
                snapshot[367] = 1;
                panel.testUpdateImage(snapshot, true);
                bool commandShown = false;
                for (auto *label : panel.findChildren<QLabel *>())
                    commandShown |= label->text() == QStringLiteral("输出命令：打开");
                valid = valid && deviceOpen->isEnabled() && deviceClose->isEnabled() && commandShown;
                snapshot[2] = 0;
                panel.testUpdateImage(snapshot, true);
                valid = valid && !deviceOpen->isEnabled() && !deviceClose->isEnabled();
                panel.testUpdateImage({}, false);
            }
            for (int benchNumber : {50, 100}) {
                for (auto *item : view->scene()->items()) {
                    if (item->data(0).toString() == QStringLiteral("DN%1").arg(benchNumber)) {
                        QGraphicsSceneMouseEvent event(QEvent::GraphicsSceneMousePress);
                        event.setButton(Qt::LeftButton);
                        view->scene()->sendEvent(item, &event);
                    }
                }
                QByteArray snapshot(512, '\0');
                snapshot[2] = static_cast<char>(benchNumber == 50 ? 4 : 8);
                snapshot[366] = static_cast<char>(0xD1);
                panel.testUpdateImage(snapshot, true);
                valid = valid && deviceOpen->isVisible() && deviceClose->isVisible() &&
                    !deviceOpen->isEnabled() && !deviceClose->isEnabled();
                snapshot[368] = static_cast<char>(0xD2);
                snapshot[benchNumber == 50 ? 369 : 370] = 1;
                panel.testUpdateImage(snapshot, true);
                bool commandShown = false;
                for (auto *label : panel.findChildren<QLabel *>())
                    commandShown |= label->text() == QStringLiteral("输出命令：打开");
                valid = valid && deviceOpen->isEnabled() && deviceClose->isEnabled() && commandShown;
                snapshot[2] = 0;
                panel.testUpdateImage(snapshot, true);
                valid = valid && !deviceOpen->isEnabled() && !deviceClose->isEnabled();
                panel.testUpdateImage({}, false);
            }
            for (auto *item : view->scene()->items()) {
                if (item->data(0).toString() == "T1") {
                    QGraphicsSceneMouseEvent event(QEvent::GraphicsSceneMousePress);
                    event.setButton(Qt::LeftButton);
                    view->scene()->sendEvent(item, &event);
                }
            }
            valid = valid && !deviceOpen->isVisible() && !deviceClose->isVisible();
        }
        auto *deviceApply = panel.findChild<QPushButton *>("deviceApplyButton");
        auto *deviceSetpoint = panel.findChild<QDoubleSpinBox *>("deviceSetpoint");
        auto *devicePermission = panel.findChild<QLabel *>("devicePermission");
        valid = valid && deviceApply && deviceApply->isVisible() && !deviceApply->isEnabled() &&
            deviceSetpoint && deviceSetpoint->isVisible() && !deviceSetpoint->isEnabled() &&
            devicePermission && devicePermission->text().contains(QStringLiteral("PLC 快照无效"));
        if (view) {
            for (auto *item : view->scene()->items()) {
                if (item->data(0).toString() == "Pump1") {
                    QGraphicsSceneMouseEvent event(QEvent::GraphicsSceneMousePress);
                    event.setButton(Qt::LeftButton);
                    view->scene()->sendEvent(item, &event);
                }
            }
        }
        const auto frequencyWidgets = panel.findChildren<QDoubleSpinBox *>();
        auto *frequency = frequencyWidgets.isEmpty() ? nullptr : frequencyWidgets.front();
        bool hasPumpStart = false;
        bool hasPumpStop = false;
        bool hasPumpSet = false;
        for (auto *button : panel.findChildren<QPushButton *>()) {
            hasPumpStart |= button->text() == QStringLiteral("启动") && button->isVisible() && !button->isEnabled();
            hasPumpStop |= button->text() == QStringLiteral("停止") && button->isVisible() && !button->isEnabled();
            hasPumpSet |= button->text() == QStringLiteral("设定频率") && button->isVisible() && !button->isEnabled();
        }
        valid = valid && frequency && frequency->minimum() == 0.0 && frequency->maximum() == 50.0 &&
            frequency->suffix() == QStringLiteral(" Hz") && hasPumpStart && hasPumpStop && hasPumpSet;
        auto *pressureTarget = panel.findChild<QDoubleSpinBox *>("pressureTargetDraft");
        auto *pressureControl = panel.findChild<QPushButton *>("pumpControlMode");
        valid = valid && pressureTarget && pressureControl && !pressureTarget->isVisible() &&
            !pressureControl->isVisible() && !pressureControl->isEnabled();
        if (view && pressureTarget && pressureControl) {
            for (auto *item : view->scene()->items()) {
                if (item->data(0).toString() == "Pump2") {
                    QGraphicsSceneMouseEvent event(QEvent::GraphicsSceneMousePress);
                    event.setButton(Qt::LeftButton);
                    view->scene()->sendEvent(item, &event);
                }
            }
            QByteArray manual(512, '\0');
            manual[2] = 1;
            manual[362] = 3;
            manual[372] = '\x41';
            manual[373] = '\x48';
            panel.testUpdateImage(manual, true);
            pressureTarget->setValue(12.5);
            pressureControl->click();
            bool draftOk = pressureTarget->isVisible() && pressureTarget->value() == 0 && !deviceApply->isEnabled();
            panel.testUpdateImage(manual, true);
            draftOk &= pressureTarget->value() == 0 && !deviceApply->isEnabled();
            pressureTarget->setValue(0.49);
            draftOk &= !deviceApply->isEnabled();
            pressureTarget->setValue(5.5);
            draftOk &= deviceApply->isEnabled() && pressureControl->isEnabled();
            pressureControl->click();
            draftOk &= !pressureTarget->isVisible();
            pressureControl->click();
            draftOk &= pressureTarget->value() == 0 && !deviceApply->isEnabled();
            std::cout << (draftOk ? "PASS" : "FAIL") << ": pressure mode clears draft before apply\n";
            valid = valid && draftOk;
            for (auto *item : view->scene()->items()) {
                if (item->data(0).toString() == "Pump1") {
                    QGraphicsSceneMouseEvent event(QEvent::GraphicsSceneMousePress);
                    event.setButton(Qt::LeftButton);
                    view->scene()->sendEvent(item, &event);
                }
            }
            valid = valid && !pressureTarget->isVisible() && !pressureControl->isVisible();
        }
        if (deviceOpen && deviceClose && deviceStop && deviceReset && deviceApply) {
            QByteArray snapshot(512, '\0');
            snapshot[2] = 1;
            snapshot[362] = 3;
            panel.testUpdateImage(snapshot, true);
            valid = valid && deviceOpen->isEnabled() && deviceClose->isEnabled() && deviceApply->isEnabled() &&
                !deviceStop->isVisible() && !deviceReset->isVisible();
            ButtonStateObserver observer;
            for (auto *button : {deviceOpen, deviceClose, deviceStop, deviceReset, deviceApply})
                button->installEventFilter(&observer);
            panel.testUpdateImage(snapshot, true);
            valid = valid && observer.changes == 0;
            for (auto *button : {deviceOpen, deviceClose, deviceStop, deviceReset, deviceApply})
                button->removeEventFilter(&observer);
            panel.testUpdateImage({}, false);
        }
        panel.resize(1024, 768);
        save("overview-compact.bmp");
        app.processEvents();
        valid = valid && view && view->verticalScrollBar()->maximum() == view->verticalScrollBar()->minimum() &&
            view->horizontalScrollBar()->maximum() == view->horizontalScrollBar()->minimum();
        auto *rightPane = panel.findChild<QWidget *>("overviewRightPane");
        auto *sidebarToggle = panel.findChild<QToolButton *>("overviewSidebarToggle");
        valid = valid && rightPane && sidebarToggle && rightPane->width() == 292;
        if (sidebarToggle) sidebarToggle->click();
        app.processEvents();
        valid = valid && rightPane && rightPane->width() == 34 && sidebarToggle &&
            sidebarToggle->toolTip() == QStringLiteral("展开右侧操作栏");
        if (sidebarToggle) sidebarToggle->click();
        app.processEvents();
        valid = valid && rightPane && rightPane->width() == 292 && sidebarToggle &&
            sidebarToggle->toolTip() == QStringLiteral("收起右侧操作栏");
        for (auto *button : panel.findChildren<QPushButton *>()) {
            if (button->text() == QStringLiteral("打开") || button->text() == QStringLiteral("应用开度"))
                valid = valid && !button->isEnabled();
        }
        std::cout << "filter=" << (filter != nullptr) << " items=" << (view ? view->scene()->items().size() : 0) << "\n";
        valid = valid && view && view->scene()->items().size() > 60;
        std::cout << (valid ? "PASS" : "FAIL") << ": offline overview rendering and control lock\n";
        app.exit(valid ? 0 : 1); });
    return app.exec();
}