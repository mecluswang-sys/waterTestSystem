#ifndef WATERTEST_PIPELINE_OVERVIEW_H
#define WATERTEST_PIPELINE_OVERVIEW_H

#include <QWidget>
#include <memory>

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
#endif

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };
}
#endif