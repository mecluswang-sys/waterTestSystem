#include "gui/PipelineOverview.h"
#include "ConfigManager.h"
#include "OverviewData.h"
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
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QScrollArea>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QTableWidget>
#include <QTabWidget>
#include <QTemporaryFile>
#include <cstring>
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
    std::cout << std::unitbuf;
    WaterTest::PipelineOverview panel;
    panel.resize(1600, 1000);
    panel.show();
    QTimer::singleShot(150, &app, [&]
                       {
        bool valid = true;
        {
            QTemporaryFile recipes;
            bool csv = recipes.open();
            if (csv) {
                recipes.write("line,model,high_pressure,low_pressure,hold_pressure,leak_limit\n"
                              "DN25,shared,8,2,4,0.1\nDN50,shared,12,3,5,0.2\n"
                              "DN100,duplicate,10,2,4,0.1\nDN100,duplicate,11,2,4,0.1\n");
                recipes.flush();
                const auto loaded = WaterTest::PipelineOverview::testRecipeFile(recipes.fileName());
                csv = loaded.size() == 2 && loaded.contains(QStringLiteral("DN25/shared/8")) &&
                      loaded.contains(QStringLiteral("DN50/shared/12"));
            }
            std::cout << (csv ? "PASS" : "FAIL") << ": CSV line identity and duplicate rejection\n";
            valid &= csv;
        }
        {
            QTemporaryFile recipes;
            bool csv = recipes.open();
            if (csv) {
                recipes.write("line,model,high_pressure,low_pressure,hold_pressure,leak_limit,"
                              "proof_ms,proof_drop_max,high_leak_ms,low_leak_ms,low_limit\n"
                              "DN25,shared,8,2,4,0.1,1000,0.2,2000,3000,0.05\n"
                              "DN50,shared,12,3,5,0.2,,,,,\n"
                              "DN100,shared,10,2,4,0.3,4000,0.4,5000,6000,0.06\n");
                recipes.flush();
                auto &config = WaterTest::ConfigManager::getInstance();
                const auto previousPath = config.getString("overview.recipe_path", "config/test_recipes.csv");
                config.setString("overview.recipe_path", recipes.fileName().toStdString());
                WaterTest::PipelineOverview recipePanel;
                config.setString("overview.recipe_path", previousPath);
                auto *line = recipePanel.findChild<QComboBox *>("testRecipeLine");
                const auto checkDraft = [&](const QString &lineName, const QStringList &expected) {
                    if (!line || line->findData(lineName) < 0)
                        return false;
                    line->setCurrentIndex(line->findData(lineName));
                    for (int index = 0; index < expected.size(); ++index) {
                        const auto *field = recipePanel.findChild<QLineEdit *>(QStringLiteral("autoMeasure%1").arg(index));
                        if (!field || field->text() != expected[index])
                            return false;
                    }
                    return true;
                };
                csv = checkDraft(QStringLiteral("DN25"), {"1000", "0.2", "2000", "3000", "0.05"}) &&
                      checkDraft(QStringLiteral("DN50"), {"", "", "", "", ""}) &&
                      checkDraft(QStringLiteral("DN100"), {"4000", "0.4", "5000", "6000", "0.06"});
            }
            std::cout << (csv ? "PASS" : "FAIL") << ": CSV automatic measurement draft by line\n";
            valid &= csv;
        }
        const auto allowed = [](QPushButton *button) { return button->property("commandAllowed").toBool(); };
        auto *plcStatus = panel.findChild<QLabel *>("overviewPlcStatus");
        const QString fault = QStringLiteral("超过 2 秒未读到一致数据");
        panel.testConnectionState(true, fault);
        bool diagnosticOk = plcStatus && plcStatus->text().contains(fault);
        panel.testConnectionState(true, {});
        diagnosticOk &= plcStatus && plcStatus->text() == QStringLiteral("PLC 在线");
        panel.testConnectionState(false, QStringLiteral("读取失败"));
        diagnosticOk &= plcStatus && plcStatus->text() == QStringLiteral("PLC 未连接：读取失败");
        std::cout << (diagnosticOk ? "PASS" : "FAIL") << ": current PLC diagnostics after recovery\n";
        valid &= diagnosticOk;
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
            valid &= statusOk;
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
        auto *filter = panel.findChild<QComboBox *>("pipelineFilter");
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
        auto *deviceScroll = panel.findChild<QScrollArea *>("overviewDeviceScroll");
        auto *automationScroll = panel.findChild<QScrollArea *>("overviewAutomationScroll");
        auto *autoTestRunList = panel.findChild<QComboBox *>("autoTestRunList");
        auto *autoTestRefresh = panel.findChild<QPushButton *>("autoTestRefresh");
        auto *autoTestStageTable = panel.findChild<QTableWidget *>("autoTestStageTable");
        auto *autoTestSummary = panel.findChild<QLabel *>("autoTestSummary");
        auto *tabs = panel.findChild<QTabWidget *>();
        {
            auto *modeTabs = panel.findChild<QTabWidget *>("overviewModeTabs");
            auto *qualityPanel = panel.findChild<QWidget *>("overviewQualityPanel");
            auto *lifetime = panel.findChild<QComboBox *>("lifetimeLine");
            auto *cvStatus = panel.findChild<QLabel *>("cvTestStatus");
            bool modes = modeTabs && modeTabs->count() == 2 && modeTabs->currentIndex() == 0 &&
                         modeTabs->tabText(0) == QStringLiteral("生产模式") &&
                         modeTabs->tabText(1) == QStringLiteral("寿命测试") &&
                         automationPanel && automationPanel->isVisible() && qualityPanel && !qualityPanel->isVisible();
            bool compactQuality = false;
            if (modes) {
                modeTabs->setCurrentIndex(1);
                app.processEvents();
                modes &= !automationPanel->isVisible() && qualityPanel->isVisible() && lifetime && lifetime->isVisible() &&
                         cvStatus && cvStatus->isVisible() && cvStatus->text().contains(QStringLiteral("尚未接入"));
                auto *submit = qualityPanel->findChild<QPushButton *>("lifetimeSubmit");
                auto *stop = qualityPanel->findChild<QPushButton *>("lifetimeStop");
                auto *cvSection = qualityPanel->findChild<QWidget *>("cvTestSection");
                auto *qualityScroll = modeTabs->findChild<QScrollArea *>("overviewQualityScroll");
                compactQuality = submit && stop && cvSection && qualityScroll && submit->isVisible() && stop->isVisible() &&
                                 submit->y() == stop->y() && submit->geometry().right() < stop->x() &&
                                 submit->height() <= 30 && stop->height() <= 30 &&
                                 qualityPanel->width() <= qualityScroll->viewport()->width() &&
                                 cvSection->y() > stop->geometry().bottom();
                if (!compactQuality && submit && stop && cvSection && qualityScroll)
                    std::cout << "lifetime geometry: submit=" << submit->y() << '/' << submit->height()
                              << " stop=" << stop->y() << '/' << stop->height() << " CV=" << cvSection->y()
                              << " panel/viewport=" << qualityPanel->width() << '/' << qualityScroll->viewport()->width() << '\n';
                if (compactQuality)
                    for (const char *name : {"cvTestFlow", "cvTestPressureDrop", "cvTestResult"}) {
                        auto *readout = cvSection->findChild<QLabel *>(name);
                        compactQuality &= readout && readout->isVisible() && readout->text() == QStringLiteral("--");
                    }
                modeTabs->setCurrentIndex(0);
                modes &= automationPanel->isVisible() && !qualityPanel->isVisible();
            }
            std::cout << (modes ? "PASS" : "FAIL") << ": production and quality mode tabs\n";
            std::cout << (compactQuality ? "PASS" : "FAIL") << ": compact lifetime controls and CV readouts\n";
            valid &= modes && compactQuality;
        }
        {
            auto *largePump = panel.findChild<QPushButton *>("testUseLargePump");
            auto *smallPump = panel.findChild<QPushButton *>("testUseSmallPump");
            auto *stopPump = panel.findChild<QPushButton *>("testStopLargePump");
            bool pumpButtons = largePump && smallPump && stopPump &&
                largePump->text() == QStringLiteral("2. 使用大泵") &&
                smallPump->text() == QStringLiteral("使用小泵") &&
                !largePump->isEnabled() && !smallPump->isEnabled() && !stopPump->isEnabled();
            if (pumpButtons) {
                QByteArray snapshot(512, '\0');
                panel.testUpdateImage(snapshot, true);
                pumpButtons &= stopPump->isEnabled() && !largePump->isEnabled();
                ButtonStateObserver observer;
                stopPump->installEventFilter(&observer);
                for (int frame = 0; frame < 10; ++frame) {
                    snapshot[405] = frame % 2;
                    snapshot[395] = frame % 2 ? 2 : 1;
                    snapshot[403] = 1;
                    panel.testUpdateImage(snapshot, frame % 2 == 0);
                    panel.testDeferredSnapshot();
                    pumpButtons &= stopPump->isEnabled() && !largePump->isEnabled();
                }
                stopPump->removeEventFilter(&observer);
                pumpButtons &= observer.changes == 0;
                auto *pumpFeedback = panel.findChild<QLabel *>("testPumpFeedback");
                snapshot[371] = 1;
                snapshot[382] = 2;
                snapshot.replace(372, 4, QByteArray::fromHex("41480000"));
                snapshot.replace(24, 4, QByteArray::fromHex("41300000"));
                snapshot[28] = 1;
                panel.testUpdateImage(snapshot, true);
                pumpButtons &= pumpFeedback && pumpFeedback->text().contains(QStringLiteral("当前泵目标 12.50")) &&
                               pumpFeedback->text().contains(QStringLiteral("P2 11.00 / P3 无有效读数")) &&
                               pumpFeedback->text().contains(QStringLiteral("T1 PID调节中"));
                panel.testUpdateImage({}, false);
                pumpButtons &= !stopPump->isEnabled();
            }
            std::cout << (pumpButtons ? "PASS" : "FAIL") << ": production pump request availability\n";
            valid &= pumpButtons;
        }
        {
            bool compact = view && deviceScroll;
            panel.resize(1024, 768);
            if (compact) {
                for (const QString &key : {QStringLiteral("S6"), QStringLiteral("Pump2")}) {
                    for (auto *item : view->scene()->items()) {
                        if (item->data(0).toString() == key) {
                            QGraphicsSceneMouseEvent event(QEvent::GraphicsSceneMousePress);
                            event.setButton(Qt::LeftButton);
                            view->scene()->sendEvent(item, &event);
                            break;
                        }
                    }
                    app.processEvents();
                    std::cout << "manual " << key.toStdString() << " height=" << deviceScroll->viewport()->height()
                              << " content=" << deviceControls->height() << " scroll=" << deviceScroll->verticalScrollBar()->maximum()
                              << " automation=" << automationScroll->viewport()->height() << " content=" << automationPanel->height()
                              << " scroll=" << automationScroll->verticalScrollBar()->maximum() << '\n';
                    compact &= deviceScroll->verticalScrollBar()->maximum() == 0;
                    compact &= automationScroll->verticalScrollBar()->maximum() == 0;
                }
                panel.testSetRecipe(QStringLiteral("DN50-Model-A"), 12, 3, 5, 0.2, QStringLiteral("DN50"));
                QByteArray recipeImage(512, '\0');
                recipeImage.replace(416, 4, QByteArray::fromHex("44323502"));
                recipeImage[423] = 1;
                panel.testUpdateImage(recipeImage, true);
                app.processEvents();
                const bool recipeFits = automationPanel->width() <= automationScroll->viewport()->width() &&
                                        panel.findChild<QComboBox *>("lifetimeRecipe") &&
                                        panel.findChild<QDoubleSpinBox *>("lifetimeHighPressure") &&
                                        panel.findChild<QPushButton *>("lifetimeSubmit");
                std::cout << (recipeFits ? "PASS" : "FAIL") << ": automation controls without scrolling with PLC staging\n";
                compact &= recipeFits;
                panel.testUpdateImage({}, false);
                for (auto *item : view->scene()->items()) {
                    if (item->data(0).toString() == QStringLiteral("P1")) {
                        QGraphicsSceneMouseEvent event(QEvent::GraphicsSceneMousePress);
                        event.setButton(Qt::LeftButton);
                        view->scene()->sendEvent(item, &event);
                        break;
                    }
                }
            }
            std::cout << (compact ? "PASS" : "FAIL") << ": compact manual controls without scrolling at 1024x768\n";
            valid &= compact;
            panel.resize(1600, 1000);
            app.processEvents();
        }
        bool recordsOk = tabs && tabs->count() == 2 && tabs->currentIndex() == 0 && automationPanel &&
            automationPanel->isVisible() && autoTestRunList && autoTestRefresh && autoTestStageTable && autoTestSummary &&
            !autoTestRunList->isVisible() && !autoTestStageTable->isVisible();
        if (recordsOk) {
            tabs->setCurrentIndex(1);
            recordsOk = tabs->tabText(1) == QStringLiteral("测试记录") && !automationPanel->isVisible() &&
                autoTestRunList->isVisible() && autoTestRefresh->isVisible() && autoTestRefresh->isEnabled() &&
                autoTestStageTable->isVisible() && autoTestSummary->isVisible();
            tabs->setCurrentIndex(0);
            recordsOk &= automationPanel->isVisible() && !autoTestStageTable->isVisible();
        }
        std::cout << (recordsOk ? "PASS" : "FAIL") << ": dedicated test records tab\n";
        valid &= recordsOk;
        {
            auto *submit = panel.findChild<QPushButton *>("dn25Submit");
            auto *high = panel.findChild<QDoubleSpinBox *>("dn25Target0");
            auto *low = panel.findChild<QDoubleSpinBox *>("dn25Target1");
            auto *hold = panel.findChild<QDoubleSpinBox *>("dn25Target2");
            auto *leak = panel.findChild<QDoubleSpinBox *>("dn25Target3");
            auto *model = panel.findChild<QComboBox *>("dn25RecipeModel");
            bool gates = submit && high && low && !hold && leak && model;
            if (gates) {
                panel.testSetRecipe(QStringLiteral("DN25-1"), 12.5, 1.5, 5.5, 0.25);
                gates &= model->currentData().toString() == QStringLiteral("DN25-1") && !high->isReadOnly() &&
                    !low->isReadOnly() && !leak->isReadOnly() && leak->value() == 0.25;
                QByteArray image(512, '\0');
                image[2] = 2;
                panel.testUpdateImage(image, true);
                gates &= !allowed(submit);
                image.replace(416, 4, QByteArray::fromHex("44323502"));
                panel.testUpdateImage(image, true);
                gates &= !allowed(submit);
                const QStringList measurement{QStringLiteral("60000"), QStringLiteral("0.25"), QStringLiteral("45000"),
                                              QStringLiteral("30000"), QStringLiteral("0.125")};
                const auto fillMeasurement = [&] {
                    for (int index = 0; index < measurement.size(); ++index) {
                        auto *field = panel.findChild<QLineEdit *>(QStringLiteral("autoMeasure%1").arg(index));
                        gates &= field != nullptr;
                        if (field)
                            field->setText(measurement[index]);
                    }
                };
                fillMeasurement();
                gates &= allowed(submit);
                high->setValue(0);
                gates &= !allowed(submit);
                high->setValue(13.5);
                low->setValue(2.5);
                leak->setValue(0.35);
                gates &= allowed(submit) && high->value() == 13.5 && low->value() == 2.5 &&
                         leak->value() == 0.35;
                leak->setValue(-1);
                gates &= !allowed(submit);
                leak->setValue(0.35);
                gates &= allowed(submit);
                image[419] = 0;
                panel.testUpdateImage(image, true);
                gates &= !allowed(submit);
                image[419] = 2;
                image[2] = 0;
                panel.testUpdateImage(image, true);
                gates &= allowed(submit) && submit->isEnabled();
                image[2] = 2;
                image[395] = 1;
                panel.testUpdateImage(image, true);
                gates &= allowed(submit);
                image[403] = 1;
                image[395] = 2;
                image[405] = 1;
                panel.testUpdateImage(image, false);
                gates &= allowed(submit) && submit->isEnabled();
                image[395] = 1;
                image[405] = 0;
                panel.testUpdateImage(image, false);
                gates &= allowed(submit) && submit->isEnabled();
                panel.testUpdateImage({}, false);
                gates &= !allowed(submit) && high->value() == 13.5;
                panel.testSetRecipe(QStringLiteral("DN25-incomplete"), 0, 0, 4, -1);
                panel.testUpdateImage(image, true);
                gates &= !allowed(submit);
                high->setValue(8);
                low->setValue(2);
                leak->setValue(0.1);
                gates &= !allowed(submit);
                fillMeasurement();
                gates &= allowed(submit);
                panel.testSetRecipe(QStringLiteral("DN25-invalid-hold"), 8, 2, 0, 0.1);
                gates &= !allowed(submit);
                high->setValue(9);
                auto *recipeStatus = panel.findChild<QLabel *>("dn25RecipeStatus");
                gates &= !allowed(submit) && recipeStatus && recipeStatus->text().contains(QStringLiteral("保压参数无效"));
            }
            std::cout << (gates ? "PASS" : "FAIL") << ": DN25 staging gates\n";
            valid &= gates;
        }
        {
            auto *line = panel.findChild<QComboBox *>("testRecipeLine");
            auto *model = panel.findChild<QComboBox *>("dn25RecipeModel");
            auto *high = panel.findChild<QDoubleSpinBox *>("dn25Target0");
            auto *submit = panel.findChild<QPushButton *>("dn25Submit");
            auto *pump = panel.findChild<QPushButton *>("testPumpStart");
            auto *feedback = panel.findChild<QLabel *>("testPumpFeedback");
            bool multi = line && model && high && submit && pump && feedback &&
                panel.findChild<QComboBox *>("autoTestLineFilter") && panel.findChild<QComboBox *>("autoTestModelFilter");
            if (multi) {
                panel.testSetRecipe(QStringLiteral("shared"), 8, 2, 4, 0.1, QStringLiteral("DN25"));
                panel.testSetRecipe(QStringLiteral("shared"), 12, 3, 5, 0.2, QStringLiteral("DN50"));
                multi &= high->value() == 12 && !submit->isEnabled() && !pump->isEnabled();
                line->setCurrentIndex(line->findData(QStringLiteral("DN25")));
                model->setCurrentIndex(model->findData(QStringLiteral("shared")));
                multi &= high->value() == 8;
                QByteArray image(512, '\0');
                image[383] = 3;
                image[352] = 1;
                panel.testUpdateImage(image, false);
                multi &= feedback->text().contains(QStringLiteral("小泵 运行中")) &&
                         feedback->text().contains(QStringLiteral("大泵 停止")) && !pump->isEnabled();
                image[383] = 0;
                panel.testUpdateImage(image, false);
                multi &= feedback->text().contains(QStringLiteral("反馈无效"));
                panel.testUpdateImage({}, false);
            }
            std::cout << (multi ? "PASS" : "FAIL") << ": multi-line recipes and pump feedback\n";
            valid &= multi;
        }
        {
            auto *recipe = panel.findChild<QComboBox *>("lifetimeRecipe");
            auto *pressure = panel.findChild<QDoubleSpinBox *>("lifetimeHighPressure");
            auto *submit = panel.findChild<QPushButton *>("lifetimeSubmit");
            auto *count = panel.findChild<QLabel *>("lifetimeOpenCount");
            auto *status = panel.findChild<QLabel *>("lifetimeStatus");
            bool lifetime = recipe && pressure && submit && count && status;
            if (lifetime) {
                lifetime &= !pressure->isReadOnly() && pressure->minimum() == 0.5;
                QByteArray image(512, '\0');
                const auto capability = WaterTest::overviewBytes(WaterTest::OverviewLifetimeJobCapability);
                std::memcpy(image.data() + 440, capability.data(), capability.size());
                const auto countBytes = WaterTest::overviewBytes(1234u);
                std::memcpy(image.data() + 444, countBytes.data(), countBytes.size());
                image[323] = 7;
                image[505] = 1;
                image[2] = 8;
                panel.testUpdateImage(image, true);
                lifetime &= count->text().contains(QStringLiteral("1234")) &&
                    !submit->isEnabled();
                const auto targetCapability = WaterTest::overviewBytes(0x44313030u);
                std::memcpy(image.data() + 480, targetCapability.data(), targetCapability.size());
                panel.testUpdateImage(image, true);
                lifetime &= submit->isEnabled();
                image[506] = 1;
                panel.testUpdateImage(image, true);
                lifetime &= status->text().contains(QStringLiteral("寿命测试进行中"));
                panel.testUpdateImage({}, false);
            }
            std::cout << (lifetime ? "PASS" : "FAIL") << ": DN100 lifetime controls and PLC count\n";
            valid &= lifetime;
        }
        {
            auto *line = panel.findChild<QComboBox *>("lifetimeLine");
            auto *recipe = panel.findChild<QComboBox *>("lifetimeRecipe");
            auto *pressure = panel.findChild<QDoubleSpinBox *>("lifetimeHighPressure");
            auto *submit = panel.findChild<QPushButton *>("lifetimeSubmit");
            auto *count = panel.findChild<QLabel *>("lifetimeOpenCount");
            auto *status = panel.findChild<QLabel *>("lifetimeStatus");
            bool lifetime = line && recipe && pressure && submit && count && status;
            if (lifetime) {
                lifetime &= line->currentData().toString() == QStringLiteral("DN100");
                line->setCurrentIndex(line->findData(QStringLiteral("DN25")));
                QByteArray dn25LifeImage(512, '\0');
                dn25LifeImage.replace(440, 4, QByteArray::fromHex("4c463033"));
                dn25LifeImage[275] = 9;
                dn25LifeImage[327] = 42;
                dn25LifeImage[328] = 6;
                dn25LifeImage[329] = static_cast<char>(0xD5);
                panel.testUpdateImage(dn25LifeImage, true);
                lifetime &= !submit->isEnabled() && count->text().contains(QStringLiteral("作业 9")) &&
                            count->text().contains(QStringLiteral("42")) && status->text().contains(QStringLiteral("寿命测试进行中"));
                line->setCurrentIndex(line->findData(QStringLiteral("DN100")));
                QByteArray image(512, '\0');
                image.replace(416, 4, QByteArray::fromHex("44323502"));
                image[423] = 1;
                panel.testUpdateImage(image, true);
                app.processEvents();
                const bool recipeFits = automationPanel->width() <= automationScroll->viewport()->width() &&
                                        panel.findChild<QComboBox *>("lifetimeRecipe") &&
                                        panel.findChild<QDoubleSpinBox *>("lifetimeHighPressure") &&
                                        panel.findChild<QPushButton *>("lifetimeSubmit");
                std::cout << (recipeFits ? "PASS" : "FAIL") << ": automation controls without scrolling with PLC staging\n";
                lifetime &= recipeFits;
                panel.testUpdateImage({}, false);
                for (auto *item : view->scene()->items()) {
                    if (item->data(0).toString() == QStringLiteral("P1")) {
                        QGraphicsSceneMouseEvent event(QEvent::GraphicsSceneMousePress);
                        event.setButton(Qt::LeftButton);
                        view->scene()->sendEvent(item, &event);
                        break;
                    }
                }
            }
            std::cout << (lifetime ? "PASS" : "FAIL") << ": DN25 lifetime controls and staging\n";
            valid &= lifetime;
        }
        valid = valid && verticalDivider && verticalDivider->width() == 2 &&
            horizontalDivider && horizontalDivider->height() == 2 &&
            deviceControls && automationPanel && deviceScroll && automationScroll &&
            deviceControls->isVisible() && automationPanel->isVisible() &&
            deviceScroll->geometry().bottom() < automationScroll->geometry().top();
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
            if (!panel.testSensorDisplay("P1").startsWith("--|"))
                std::cerr << "FAIL: P1 expected expired reading after 1600 ms; got "
                          << panel.testSensorDisplay("P1").toStdString() << '\n';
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
                snapshot[383] = 3;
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
                QByteArray feedbackOnly(512, '\0');
                feedbackOnly[352] = 1;
                feedbackOnly[383] = 1;
                panel.testUpdateImage(feedbackOnly, false);
                const QString pumpStatus = panel.testSensorDisplay("Pump1");
                valid = valid && pumpStatus.startsWith(QStringLiteral("运行|")) &&
                    pumpStatus.contains(QStringLiteral("I0.0")) &&
                    pumpStatus.contains(QStringLiteral("控制映射未确认"));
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
                bool animationOk = stopped != moving && moving != movingNext;
                snapshot[209] = 1;
                panel.testUpdateImage(snapshot, false);
                const QImage faultBusy = captureValve();
                snapshot[336] = 0;
                panel.testUpdateImage(snapshot, false);
                animationOk &= faultBusy == captureValve();
                std::cout << (animationOk ? "PASS" : "FAIL") << ": ball valve motion and fault suppression\n";
                valid &= animationOk;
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
                !allowed(deviceOpen) && !allowed(deviceClose);
            if (deviceOpen && deviceClose) {
                QByteArray snapshot(512, '\0');
                snapshot[2] = 2;
                panel.testUpdateImage(snapshot, true);
                valid = valid && !allowed(deviceOpen) && !allowed(deviceClose);
                snapshot[366] = static_cast<char>(0xD1);
                panel.testUpdateImage(snapshot, true);
                valid = valid && allowed(deviceOpen) && allowed(deviceClose);
                snapshot[367] = 1;
                panel.testUpdateImage(snapshot, true);
                bool commandShown = false;
                for (auto *label : panel.findChildren<QLabel *>())
                    commandShown |= label->text() == QStringLiteral("输出命令：打开");
                valid = valid && allowed(deviceOpen) && allowed(deviceClose) && commandShown;
                snapshot[2] = 0;
                panel.testUpdateImage(snapshot, true);
                valid = valid && allowed(deviceOpen) && allowed(deviceClose);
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
                    !allowed(deviceOpen) && !allowed(deviceClose);
                snapshot[368] = static_cast<char>(0xD2);
                snapshot[benchNumber == 50 ? 369 : 370] = 1;
                panel.testUpdateImage(snapshot, true);
                bool commandShown = false;
                for (auto *label : panel.findChildren<QLabel *>())
                    commandShown |= label->text() == QStringLiteral("输出命令：打开");
                valid = valid && allowed(deviceOpen) && allowed(deviceClose) && commandShown;
                snapshot[2] = 0;
                panel.testUpdateImage(snapshot, true);
                valid = valid && allowed(deviceOpen) && allowed(deviceClose);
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
        valid = valid && deviceApply && deviceApply->isVisible() && !allowed(deviceApply) &&
            deviceSetpoint && deviceSetpoint->isVisible() && deviceSetpoint->isEnabled() &&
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
            hasPumpStart |= button->text() == QStringLiteral("启动") && button->isVisible() && !allowed(button);
            hasPumpStop |= button->text() == QStringLiteral("停止") && button->isVisible() && !allowed(button);
            hasPumpSet |= button->text() == QStringLiteral("设定频率") && button->isVisible() && !allowed(button);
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
            auto *permission = panel.findChild<QLabel *>("devicePermission");
            panel.testUpdateImage(manual, false);
            bool idleDiagnostics = permission && permission->text().contains(QStringLiteral("尚未就绪")) && !allowed(deviceOpen);
            manual[405] = 1;
            panel.testUpdateImage(manual, false);
            idleDiagnostics &= permission && permission->text().contains(QStringLiteral("忙位为 1")) && !allowed(deviceOpen);
            manual[405] = 0;
            manual[395] = 7;
            panel.testUpdateImage(manual, false);
            idleDiagnostics &= permission && permission->text().contains(QStringLiteral("尚未就绪")) && !allowed(deviceOpen);
            panel.testUpdateImage(manual, true);
            idleDiagnostics &= permission && permission->text().contains(QStringLiteral("请求通道就绪")) && allowed(deviceOpen);
            manual[403] = 6;
            panel.testUpdateImage(manual, true);
            idleDiagnostics &= permission && permission->text().contains(QStringLiteral("请求序号 7 与确认序号 6")) && !allowed(deviceOpen);
            panel.testUpdateImage({}, false);
            idleDiagnostics &= permission && permission->text().contains(QStringLiteral("快照无效")) && !allowed(deviceOpen);
            manual[403] = 0;
            panel.testUpdateImage(manual, true);
            bool defaultPressure = pressureControl->isChecked() && pressureTarget->isVisible() && !allowed(deviceApply);
            pressureTarget->setValue(5.5);
            auto *recipeLine = panel.findChild<QComboBox *>("testRecipeLine");
            defaultPressure &= recipeLine != nullptr;
            if (recipeLine) {
                const int originalLine = recipeLine->currentIndex();
                for (const int line : {25, 50, 100}) {
                    const int index = recipeLine->findData(QString("DN%1").arg(line));
                    defaultPressure &= index >= 0;
                    recipeLine->setCurrentIndex(index);
                    panel.testUpdateImage(manual, true);
                    defaultPressure &= pressureControl->isChecked() && pressureTarget->isVisible() &&
                                       pressureTarget->value() == 5.5 && allowed(deviceApply);
                }
                recipeLine->setCurrentIndex(originalLine);
            }
            std::cout << (defaultPressure ? "PASS" : "FAIL") << ": default large pump pressure control across recipe lines\n";
            valid &= defaultPressure;
            manual[16] = '\x3f';
            manual[17] = '\x80';
            manual[20] = 1;
            bool heldDisplay = true;
            for (int cycle = 0; cycle < 3; ++cycle) {
                panel.testUpdateImage(manual, true);
                heldDisplay &= allowed(deviceOpen);
                panel.testDeferredSnapshot();
                heldDisplay &= allowed(deviceOpen) && allowed(deviceApply) &&
                               panel.testSensorDisplay("P1").startsWith("1.000|");
            }
            QEventLoop expiry;
            QTimer deferredReads;
            QObject::connect(&deferredReads, &QTimer::timeout, &panel, [&panel] { panel.testDeferredSnapshot(); });
            deferredReads.start(100);
            QTimer::singleShot(2600, &expiry, &QEventLoop::quit);
            expiry.exec();
            deferredReads.stop();
            heldDisplay &= panel.testSensorDisplay("P1").startsWith("--|") && !allowed(deviceOpen);
            std::cout << (heldDisplay ? "PASS" : "FAIL") << ": display holds across overlapping reads, expires without renewal\n";
            valid &= heldDisplay;
            std::cout << (idleDiagnostics ? "PASS" : "FAIL") << ": no-click command lock reasons\n";
            valid &= idleDiagnostics;
            panel.testUpdateImage(manual, true);
            pressureTarget->setValue(12.5);
            pressureControl->click();
            pressureControl->click();
            bool draftOk = pressureTarget->isVisible() && pressureTarget->value() == 0 && !allowed(deviceApply);
            panel.testUpdateImage(manual, true);
            draftOk &= pressureTarget->value() == 0 && !allowed(deviceApply);
            pressureTarget->setValue(0.49);
            draftOk &= !allowed(deviceApply);
            pressureTarget->setValue(5.5);
            draftOk &= allowed(deviceApply) && pressureControl->isEnabled();
            pressureControl->click();
            draftOk &= !pressureTarget->isVisible();
            pressureControl->click();
            draftOk &= pressureTarget->value() == 0 && !allowed(deviceApply);
            std::cout << (draftOk ? "PASS" : "FAIL") << ": pressure mode clears draft before apply\n";
            valid &= draftOk;
            manual[371] = 1;
            panel.testUpdateImage(manual, true);
            ButtonStateObserver pumpObserver;
            for (auto *button : {deviceOpen, deviceClose, deviceApply, pressureControl})
                button->installEventFilter(&pumpObserver);
            for (int frame = 0; frame < 10; ++frame) {
                manual[405] = frame % 2;
                panel.testUpdateImage(manual, true);
                panel.testDeferredSnapshot();
            }
            panel.testUpdateImage({}, false);
            bool stable = pumpObserver.changes == 0;
            for (auto *button : {deviceOpen, deviceClose, deviceApply, pressureControl})
                button->removeEventFilter(&pumpObserver);
            panel.testUpdateImage({}, false);
            deviceOpen->click();
            bool queued = false;
            for (auto *label : panel.findChildren<QLabel *>()) queued |= label->text() == QStringLiteral("等待通信线程处理");
            stable &= queued && pressureTarget->isVisible() && pressureControl->isChecked() && deviceOpen->isEnabled() &&
                      !allowed(deviceOpen) && !allowed(deviceClose) && !allowed(deviceApply);
            std::cout << (stable ? "PASS" : "FAIL") << ": large pump click dispatch without display snapshot\n";
            valid &= stable;
            for (auto *item : view->scene()->items()) {
                if (item->data(0).toString() == "Pump1") {
                    QGraphicsSceneMouseEvent event(QEvent::GraphicsSceneMousePress);
                    event.setButton(Qt::LeftButton);
                    view->scene()->sendEvent(item, &event);
                }
            }
            valid = valid && !pressureTarget->isVisible() && !pressureControl->isVisible();
        }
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
            if (!panel.testSensorDisplay("P1").startsWith("--|"))
                std::cerr << "FAIL: P1 expected expired reading after 1600 ms; got "
                          << panel.testSensorDisplay("P1").toStdString() << '\n';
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
                snapshot[383] = 3;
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
                QByteArray feedbackOnly(512, '\0');
                feedbackOnly[352] = 1;
                feedbackOnly[383] = 1;
                panel.testUpdateImage(feedbackOnly, false);
                const QString pumpStatus = panel.testSensorDisplay("Pump1");
                valid = valid && pumpStatus.startsWith(QStringLiteral("运行|")) &&
                    pumpStatus.contains(QStringLiteral("I0.0")) &&
                    pumpStatus.contains(QStringLiteral("控制映射未确认"));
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
                bool animationOk = stopped != moving && moving != movingNext;
                snapshot[209] = 1;
                panel.testUpdateImage(snapshot, false);
                const QImage faultBusy = captureValve();
                snapshot[336] = 0;
                panel.testUpdateImage(snapshot, false);
                animationOk &= faultBusy == captureValve();
                std::cout << (animationOk ? "PASS" : "FAIL") << ": ball valve motion and fault suppression\n";
                valid &= animationOk;
                panel.testUpdateImage({}, false);
            }
        }
        valid = valid && view && view->verticalScrollBar()->value() == view->verticalScrollBar()->minimum() &&
            view->verticalScrollBar()->maximum() == view->verticalScrollBar()->minimum() &&
            view->horizontalScrollBar()->maximum() == view->horizontalScrollBar()->minimum();
        return valid ? 0 : 1; });
    return app.exec();
}
