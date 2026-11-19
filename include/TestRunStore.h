#ifndef WATERTEST_TEST_RUN_STORE_H
#define WATERTEST_TEST_RUN_STORE_H

#include <QSqlDatabase>
#include <string>

namespace WaterTest::Internal
{
    bool createTestRunTables(QSqlDatabase &database, std::string &lastError);
}

#endif