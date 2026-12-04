#include "OverviewData.h"
#include <cmath>
#include <iostream>
#include <limits>

int main()
{
    int checks = 0;
    int failures = 0;
    auto check = [&checks, &failures](bool condition)
    {
        ++checks;
        if (!condition)
        {
            ++failures;
            std::cerr << "FAIL assertion " << checks << '\n';
        }
    };
    const std::array<std::string, 3> expected = {
        "S6 P4 S7 A1 P5 T2 TEMP21 FLOW25 P6 P7 DN25 P8 T3 S8 ",
        "S9 P9 S10 A2 P10 T4 TEMP22 FLOW26 P11 P12 DN50 P13 T5 S11 ",
        "S12 P14 S13 P15 T6 TEMP23 FLOW27 P16 P17 S14 A3 DN100 P18 T7 S15 "};
    for (int branch = 0; branch < 3; ++branch)
    {
        std::string actual;
        for (const auto &device : WaterTest::overviewBranch(branch))
            actual += device.key + " ";
        check(actual == expected[branch]);
    }
    check(WaterTest::overviewBranch(-1).empty());
    check(WaterTest::overviewBranch(3).empty());
    const unsigned char realBytes[] = {0x42, 0x0C, 0x00, 0x00};
    check(WaterTest::overviewReal(realBytes) == 35.0f);
    for (uint32_t value : {0u, 1u, 65535u, 0xFFFFFFFFu})
    {
        const auto bytes = WaterTest::overviewBytes(value);
        check(WaterTest::overviewUInt(bytes.data(), 4) == value);
    }
    for (int valve = 1; valve <= 15; ++valve)
    {
        check(WaterTest::overviewCommandValid(1, valve, 0));
        check(WaterTest::overviewCommandValid(1, valve, 1));
        check(WaterTest::overviewCommandValid(1, valve, 2));
        check(WaterTest::overviewCommandValid(2, valve, 0));
    }
    for (int valve = 1; valve <= 7; ++valve)
    {
        for (double value : {0.0, 35.5, 100.0})
            check(WaterTest::overviewCommandValid(3, valve, value));
    }
    check(WaterTest::overviewCommandValid(3, 1, 50));
    check(WaterTest::overviewCommandValid(3, 2, 50));
    check(!WaterTest::overviewCommandValid(1, 0, 1));
    check(!WaterTest::overviewCommandValid(1, 16, 1));
    check(!WaterTest::overviewCommandValid(1, 1, 1.5));
    check(!WaterTest::overviewCommandValid(3, 8, 50));
    check(!WaterTest::overviewCommandValid(3, 1, -1));
    check(!WaterTest::overviewCommandValid(3, 1, 101));
    check(!WaterTest::overviewCommandValid(3, 1, std::numeric_limits<double>::quiet_NaN()));
    check(!WaterTest::overviewCommandValid(3, 1, std::numeric_limits<double>::infinity()));
    check(WaterTest::overviewCommandValid(4, 1, 0));
    for (int number = 1; number <= 7; ++number)
        check(WaterTest::overviewGroup(WaterTest::OverviewKind::Regulator, number) == number / 2);
    check(WaterTest::overviewGroup(WaterTest::OverviewKind::BallValve, 5) == 0);
    check(WaterTest::overviewGroup(WaterTest::OverviewKind::BallValve, 6) == 1);
    check(WaterTest::overviewGroup(WaterTest::OverviewKind::BallValve, 9) == 2);
    check(WaterTest::overviewGroup(WaterTest::OverviewKind::BallValve, 14) == 3);
    check(WaterTest::overviewGroup(WaterTest::OverviewKind::Pump, 1) == 0);
    check(WaterTest::overviewGroup(WaterTest::OverviewKind::Pump, 2) == 0);
    check(WaterTest::overviewGroup(WaterTest::OverviewKind::Pump, 3) == -1);
    check(WaterTest::overviewCommandValid(4, 1, 0));
    check(WaterTest::overviewCommandValid(4, 2, 1));
    check(!WaterTest::overviewCommandValid(4, 1, 0.5));
    check(!WaterTest::overviewCommandValid(4, 3, 1));
    for (double hz : {0.0, 25.0, 50.0})
    {
        check(WaterTest::overviewCommandValid(5, 1, hz));
        check(WaterTest::overviewCommandValid(5, 2, hz));
        check(std::abs(WaterTest::overviewPumpFrequencyHz(WaterTest::overviewPumpFrequencyRaw(hz)) - hz) < 0.0001);
    }
    check(!WaterTest::overviewCommandValid(5, 1, -0.1));
    check(!WaterTest::overviewCommandValid(5, 2, 50.1));
    check(!WaterTest::overviewCommandValid(5, 3, 25));
    check(WaterTest::overviewCommandValid(8, 2, 0.5));
    check(WaterTest::overviewCommandValid(8, 2, 24.6));
    check(WaterTest::overviewCommandValid(8, 2, 25.0));
    check(!WaterTest::overviewCommandValid(8, 2, 0.4));
    check(!WaterTest::overviewCommandValid(8, 2, 25.01));
    check(WaterTest::overviewPumpFrequencyRaw(0) == 0);
    check(WaterTest::overviewPumpFrequencyRaw(50) == 27648);
    check(WaterTest::overviewPumpFrequencyHz(-1) < 0);
    check(WaterTest::overviewPumpFrequencyHz(27649) < 0);
    check(WaterTest::overviewPumpStateBits(false, false) == 0);
    check(WaterTest::overviewPumpStateBits(true, false) == 1);
    check(WaterTest::overviewPumpStateBits(false, true) == 2);
    check(WaterTest::overviewPumpStateBits(true, true) == 3);
    using WaterTest::OverviewFlowState;
    check(WaterTest::overviewPumpPathState(false, true, false, 3, 3) == OverviewFlowState::Unknown);
    check(WaterTest::overviewPumpPathState(true, false, false, 3, 3) == OverviewFlowState::Stopped);
    check(WaterTest::overviewPumpPathState(true, true, false, 3, 3) == OverviewFlowState::PathReady);
    check(WaterTest::overviewPumpPathState(true, true, false, 2, 3) == OverviewFlowState::Stopped);
    check(WaterTest::overviewPumpPathState(true, true, false, 1, 3) == OverviewFlowState::Unknown);
    check(WaterTest::overviewPumpPathState(true, true, true, 3, 3) == OverviewFlowState::Fault);
    check(WaterTest::overviewPumpPathState(true, true, false, 4, 3) == OverviewFlowState::Fault);
    check(WaterTest::overviewMeasuredFlowState(true, 0, 0.0) == OverviewFlowState::Stopped);
    check(WaterTest::overviewMeasuredFlowState(true, 0, 0.2) == OverviewFlowState::Flowing);
    check(WaterTest::overviewMeasuredFlowState(false, 0, 0.2) == OverviewFlowState::Unknown);
    check(WaterTest::overviewMeasuredFlowState(true, 7, 0.2) == OverviewFlowState::Fault);
    const uint8_t openBranchValves[] = {3, 3, 3};
    const uint8_t healthyBranchValves[] = {0, 0, 0};
    check(WaterTest::overviewBranchFlowState(true, 0, 0.5, openBranchValves, healthyBranchValves, 3) == OverviewFlowState::Flowing);
    check(WaterTest::overviewBranchFlowState(true, 0, 0.0, openBranchValves, healthyBranchValves, 3) == OverviewFlowState::Stopped);
    const uint8_t closedBranchValve[] = {3, 2, 3};
    check(WaterTest::overviewBranchFlowState(true, 0, 0.0, closedBranchValve, healthyBranchValves, 3) == OverviewFlowState::Stopped);
    check(WaterTest::overviewBranchFlowState(true, 0, 0.5, closedBranchValve, healthyBranchValves, 3) == OverviewFlowState::Fault);
    const uint8_t unknownBranchValve[] = {3, 1, 3};
    check(WaterTest::overviewBranchFlowState(true, 0, 0.5, unknownBranchValve, healthyBranchValves, 3) == OverviewFlowState::Unknown);
    const uint8_t faultBranchValve[] = {3, 4, 3};
    check(WaterTest::overviewBranchFlowState(true, 0, 0.0, faultBranchValve, healthyBranchValves, 3) == OverviewFlowState::Fault);
    const OverviewFlowState readyPumpPaths[] = {OverviewFlowState::PathReady, OverviewFlowState::Stopped};
    const OverviewFlowState flowingBranch[] = {OverviewFlowState::Flowing, OverviewFlowState::Stopped, OverviewFlowState::Stopped};
    check(WaterTest::overviewSharedFlowState(readyPumpPaths, 2, flowingBranch, 3) == OverviewFlowState::Flowing);
    const OverviewFlowState stoppedBranches[] = {OverviewFlowState::Stopped, OverviewFlowState::Stopped, OverviewFlowState::Stopped};
    check(WaterTest::overviewSharedFlowState(readyPumpPaths, 2, stoppedBranches, 3) == OverviewFlowState::PathReady);
    const OverviewFlowState stoppedPumpPaths[] = {OverviewFlowState::Stopped, OverviewFlowState::Stopped};
    check(WaterTest::overviewSharedFlowState(stoppedPumpPaths, 2, stoppedBranches, 3) == OverviewFlowState::Stopped);
    const OverviewFlowState unknownPumpPaths[] = {OverviewFlowState::Unknown, OverviewFlowState::Stopped};
    check(WaterTest::overviewSharedFlowState(unknownPumpPaths, 2, stoppedBranches, 3) == OverviewFlowState::Unknown);
    const OverviewFlowState faultPumpPaths[] = {OverviewFlowState::Fault, OverviewFlowState::Stopped};
    check(WaterTest::overviewSharedFlowState(faultPumpPaths, 2, stoppedBranches, 3) == OverviewFlowState::Fault);
    for (double hz : {0.0, 25.0, 50.0})
    {
        const auto pumpRequest = WaterTest::overviewRequest(5, 1, static_cast<float>(hz), 7);
        check(pumpRequest[1] == 1 && pumpRequest[2] == 5 && pumpRequest[3] == 1);
        check(WaterTest::overviewReal(pumpRequest.data() + 4) == static_cast<float>(hz));
    }
    const auto pumpStart = WaterTest::overviewRequest(4, 2, 1.0f, 8);
    check(pumpStart[1] == 1 && pumpStart[2] == 4 && pumpStart[3] == 2);
    check(WaterTest::overviewReal(pumpStart.data() + 4) == 1.0f);
    check(WaterTest::overviewGroup(WaterTest::OverviewKind::Bench, 25) == 1);
    check(WaterTest::overviewGroup(WaterTest::OverviewKind::Bench, 50) == 2);
    check(WaterTest::overviewGroup(WaterTest::OverviewKind::Bench, 100) == 3);
    check(WaterTest::overviewGroup(WaterTest::OverviewKind::Bench, 75) == -1);
    check(WaterTest::overviewCommandValid(7, 25, 0.0));
    check(WaterTest::overviewCommandValid(7, 25, 1.0));
    check(WaterTest::overviewCommandValid(7, 50, 1.0));
    check(WaterTest::overviewCommandValid(7, 100, 0.0));
    check(!WaterTest::overviewCommandValid(7, 75, 1.0));
    check(!WaterTest::overviewCommandValid(7, 25, 2.0));
    const auto benchRequest = WaterTest::overviewRequest(7, 25, 1.0f, 9);
    check(benchRequest[2] == 7 && benchRequest[3] == 25 && WaterTest::overviewReal(benchRequest.data() + 4) == 1.0f);
    const auto bench50Request = WaterTest::overviewRequest(7, 50, 1.0f, 10);
    const auto bench100Request = WaterTest::overviewRequest(7, 100, 0.0f, 11);
    check(bench50Request[2] == 7 && bench50Request[3] == 50 && WaterTest::overviewReal(bench50Request.data() + 4) == 1.0f);
    check(bench100Request[2] == 7 && bench100Request[3] == 100 && WaterTest::overviewReal(bench100Request.data() + 4) == 0.0f);
    std::array<unsigned char, 512> benchSnapshot{};
    benchSnapshot[366] = 0xD1;
    check(WaterTest::overviewBenchInterfaceAvailable(benchSnapshot.data(), 25));
    check(!WaterTest::overviewBenchInterfaceAvailable(benchSnapshot.data(), 50));
    check(!WaterTest::overviewBenchInterfaceAvailable(benchSnapshot.data(), 100));
    benchSnapshot[368] = 0xD2;
    check(WaterTest::overviewBenchInterfaceAvailable(benchSnapshot.data(), 50));
    check(WaterTest::overviewBenchInterfaceAvailable(benchSnapshot.data(), 100));
    check(WaterTest::overviewBenchStatusOffset(25) == 367 && WaterTest::overviewBenchStatusOffset(50) == 369 &&
          WaterTest::overviewBenchStatusOffset(100) == 370);
    const auto request = WaterTest::overviewRequest(3, 3, 35.0f, 0xFFFFFFFFu);
    check(request[1] == 1 && request[2] == 3 && request[3] == 3);
    check(WaterTest::overviewReal(request.data() + 4) == 35.0f);
    check(WaterTest::overviewUInt(request.data() + 8, 4) == 0xFFFFFFFFu);
    std::array<unsigned char, 512> snapshot{};
    snapshot[1] = 1;
    snapshot[7] = snapshot[511] = 2;
    check(WaterTest::overviewSnapshotValid(snapshot.data(), snapshot.size(), 2, 2));
    check(!WaterTest::overviewSnapshotValid(snapshot.data(), snapshot.size(), 2, 4));
    check(!WaterTest::overviewSnapshotValid(snapshot.data(), 16, 2, 2));
    snapshot[7] = snapshot[511] = 3;
    check(!WaterTest::overviewSnapshotValid(snapshot.data(), snapshot.size(), 3, 3));
    snapshot[1] = 2;
    check(!WaterTest::overviewSnapshotValid(snapshot.data(), snapshot.size(), 3, 3));
    std::cout << (failures == 0 ? "PASS: " : "FAIL: ") << checks
              << " overview topology/protocol assertions, failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}