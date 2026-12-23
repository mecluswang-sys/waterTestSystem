#ifndef WATERTEST_PIPELINE_OVERVIEW_H
#define WATERTEST_PIPELINE_OVERVIEW_H

#include <QWidget>
#include <memory>
#include <string>

namespace WaterTest
{
    class PipelineOverview : public QWidget
    {
        Q_OBJECT
    public:
        explicit PipelineOverview(QWidget *parent = nullptr);
        ~PipelineOverview() override;
#ifdef WATERTEST_OVERVIEW_TEST
        void testUpdateImage(const QByteArray &data, bool ready);
        void testDeferredSnapshot();
        void testConnectionState(bool connected, const QString &message);
        QString testSensorDisplay(const std::string &key) const;
        void testSetRecipe(const QString &model, double high, double low, double hold, double leak,
                           const QString &line = QStringLiteral("DN25"));
        static QStringList testRecipeFile(const QString &path);
#endif

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };
}
#endif