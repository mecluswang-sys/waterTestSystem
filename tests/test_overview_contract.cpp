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
    std::array<unsigned char, 512> snapshot{};
    snapshot[406] = 0xA5;
    snapshot[407] = 0xD1;
    const auto runBytes = WaterTest::overviewBytes(123u);
    std::memcpy(snapshot.data() + 408, runBytes.data(), runBytes.size());
    snapshot[412] = 4;
    snapshot[413] = 30;
    snapshot[414] = 1;
    check(snapshot[406] == 0xA5 && snapshot[407] == 0xD1 &&
          WaterTest::overviewUInt(snapshot.data() + 408, 4) == 123u &&
          snapshot[412] == 4 && snapshot[413] == 30 && snapshot[414] == 1);
    check(WaterTest::overviewAutoTestIndex(snapshot.data()).line == 25);
    snapshot[407] = 0xD2;
    for (const int line : {25, 50, 100})
    {
        snapshot[415] = static_cast<unsigned char>(line);
        const auto index = WaterTest::overviewAutoTestIndex(snapshot.data());
        check(index.line == line && index.runId == 123u && index.state == 4 && index.subStep == 30 && index.result == 1);
    }
    snapshot[415] = 0;
    check(WaterTest::overviewAutoTestIndex(snapshot.data()).runId == 0);
    snapshot[415] = 100;
    for (unsigned char state : {14, 15, 16, 17})
    {
        snapshot[412] = state;
        snapshot[414] = static_cast<unsigned char>(state - 13);
        snapshot[413] = 20;
        check(!WaterTest::overviewAutoTestIndex(snapshot.data()).hasFinalResult());
        snapshot[413] = 90;
        check(WaterTest::overviewAutoTestIndex(snapshot.data()).hasFinalResult());
        snapshot[414] = 0;
        check(!WaterTest::overviewAutoTestIndex(snapshot.data()).hasFinalResult());
    }
    snapshot[412] = 17;
    snapshot[414] = 2;
    snapshot[413] = 20;
    check(!WaterTest::overviewAutoTestIndex(snapshot.data()).hasFinalResult());
    snapshot[413] = 90;
    check(WaterTest::overviewAutoTestIndex(snapshot.data()).hasFinalResult());
    snapshot[412] = 16;
    check(!WaterTest::overviewAutoTestIndex(snapshot.data()).hasFinalResult());
    check(!WaterTest::dn25TargetsAvailable(snapshot.data()));
    const auto capability = WaterTest::overviewBytes(0x44323502u);
    std::memcpy(snapshot.data() + 416, capability.data(), 4);
    check(WaterTest::dn25TargetsAvailable(snapshot.data()));
    ++snapshot[419];
    check(!WaterTest::dn25TargetsAvailable(snapshot.data()));
    WaterTest::DN25Targets targets{25.0, 0.5, 8.25, 0.15};
    check(WaterTest::writeOverviewMeasureSettings(17, {60000, 0.25f, 45000, 30000, 0.125f},
                                                  [&](int offset, int size, const unsigned char *bytes)
                                                  {
                                                      check(offset == 516 && size == 24);
                                                      check(WaterTest::overviewUInt(bytes, 4) == 17);
                                                      check(WaterTest::overviewUInt(bytes + 4, 4) == 60000);
                                                      check(WaterTest::overviewReal(bytes + 8) == 0.25f);
                                                      check(WaterTest::overviewUInt(bytes + 12, 4) == 45000);
                                                      check(WaterTest::overviewUInt(bytes + 16, 4) == 30000);
                                                      check(WaterTest::overviewReal(bytes + 20) == 0.125f);
                                                      return true;
                                                  }));
    for (int failure = 0; failure <= 3; ++failure)
    {
        int calls = 0;
        const bool success = WaterTest::writeOverviewRequest(9, 25, 0, 17, &targets,
                                                             [&](int offset, int size, const unsigned char *bytes)
                                                             {
                                                                 if (calls == 0)
                                                                     check(offset == 448 && size == 24 && WaterTest::overviewReal(bytes) == 25 &&
                                                                           WaterTest::overviewReal(bytes + 4) == 0.5 && WaterTest::overviewReal(bytes + 8) == 0.0 &&
                                                                           std::abs(WaterTest::overviewReal(bytes + 12) - 0.15) < 0.000001 &&
                                                                           WaterTest::overviewUInt(bytes + 16, 4) == 17);
                                                                 else if (calls == 1)
                                                                     check(offset == 384 && size == 8 && bytes[2] == 9 && bytes[3] == 25);
                                                                 else
                                                                     check(offset == 392 && size == 4 && WaterTest::overviewUInt(bytes, 4) == 17);
                                                                 return calls++ != failure;
                                                             });
        check(success == (failure == 3) && calls == (failure == 3 ? 3 : failure + 1));
    }
    for (int index = 0; index < 3; ++index)
    {
        targets[index] = std::nan("");
        check(!WaterTest::dn25TargetsValid(targets));
        targets[index] = 25.01;
        check(!WaterTest::dn25TargetsValid(targets));
        targets[index] = 0.49;
        check(!WaterTest::dn25TargetsValid(targets));
        targets[index] = 1;
    }
    targets[3] = std::nan("");
    check(!WaterTest::dn25TargetsValid(targets));
    targets[3] = -0.01;
    check(!WaterTest::dn25TargetsValid(targets));
    targets[3] = 25.01;
    check(!WaterTest::dn25TargetsValid(targets));
    snapshot[1] = 1;
    snapshot[7] = snapshot[511] = 2;
    check(WaterTest::overviewSnapshotValid(snapshot.data(), snapshot.size(), 2, 2));
    check(!WaterTest::overviewSnapshotValid(snapshot.data(), snapshot.size(), 2, 4));
    check(!WaterTest::overviewSnapshotValid(snapshot.data(), 16, 2, 2));
    snapshot[7] = snapshot[511] = 3;
    check(!WaterTest::overviewSnapshotValid(snapshot.data(), snapshot.size(), 3, 3));
    snapshot[1] = 2;
    check(!WaterTest::overviewSnapshotValid(snapshot.data(), snapshot.size(), 3, 3));
    check(WaterTest::overviewCommandValid(9, 100, 0.0));
    const WaterTest::DN25Targets targetsWithoutHold{10.0, 2.0, std::nan(""), 0.5};
    for (const int device : {25, 50, 100})
    {
        check(WaterTest::overviewTargetsValid(device, targetsWithoutHold));
        check(!WaterTest::overviewTargetsValid(device, {10.0, 0.0, 2.0, 0.5}));
        check(WaterTest::writeOverviewRequest(9, device, 0.0f, 17, &targetsWithoutHold,
                                              [&check](int offset, int, const unsigned char *bytes)
                                              {
                                                  if (offset == 448)
                                                      check(WaterTest::overviewUInt(bytes + 8, 4) == 0);
                                                  return true;
                                              }));
    }
    check(WaterTest::overviewCommandValid(9, 50, 0.0));
    check(WaterTest::overviewCommandValid(10, 100, 0.0));
    check(WaterTest::overviewCommandValid(10, 100, 1.0));
    check(!WaterTest::overviewCommandValid(10, 100, 2.0));
    for (const int device : {25, 50, 100})
    {
        check(WaterTest::overviewCommandValid(10, device, 1.0));
        check(WaterTest::overviewCommandValid(13, device, 0.0));
    }
    check(WaterTest::overviewCommandValid(12, 2, 0.0));
    check(!WaterTest::overviewCommandValid(12, 1, 0.0));
    check(!WaterTest::overviewCommandValid(12, 2, 1.0));
    check(WaterTest::overviewCommandValid(11, 25, 0.5));
    check(WaterTest::overviewCommandValid(11, 100, 25.0));
    check(WaterTest::overviewCommandValid(11, 50, 10.0));
    check(WaterTest::overviewCommandValid(11, 1, 10.0));
    check(!WaterTest::overviewCommandValid(11, 1, 0.0));
    check(!WaterTest::overviewCommandValid(11, 100, 0.0));
    check(!WaterTest::overviewCommandValid(11, 25, 25.01));
    const auto recipeIdentity = WaterTest::overviewRecipeIdentity("DN100/DN100");
    check(recipeIdentity != 0 && recipeIdentity == WaterTest::overviewRecipeIdentity("DN100/DN100"));
    int identityCalls = 0;
    WaterTest::DN25Targets lifeTargets{12.0, 1.0, 5.0, 0.2};
    check(WaterTest::writeOverviewRequest(9, 100, 0, 29, &lifeTargets, [&](int offset, int size, const unsigned char *bytes)
                                          {
            if (identityCalls++ == 0)
                check(offset == 448 && size == 24 && WaterTest::overviewUInt(bytes + 20, 4) == recipeIdentity);
            return true; }, recipeIdentity));
    std::array<unsigned char, 512> lifeSnapshot{};
    const auto lifeCapability = WaterTest::overviewBytes(WaterTest::OverviewLifetimeCapability);
    std::memcpy(lifeSnapshot.data() + 440, lifeCapability.data(), lifeCapability.size());
    check(WaterTest::overviewLifetimeAvailable(lifeSnapshot.data()));
    lifeSnapshot[447] = 15;
    lifeSnapshot[505] = 1;
    lifeSnapshot[506] = 1;
    lifeSnapshot[327] = 42;
    lifeSnapshot[328] = 3;
    lifeSnapshot[329] = 0xD5;
    const auto dn100Life = WaterTest::overviewLifetimeStatus(lifeSnapshot.data(), 100);
    const auto dn25Life = WaterTest::overviewLifetimeStatus(lifeSnapshot.data(), 25);
    check(dn100Life.available && dn100Life.countValid && dn100Life.active && dn100Life.count == 15);
    check(dn25Life.available && dn25Life.countValid && dn25Life.awaitingDecision && !dn25Life.active && dn25Life.count == 42);
    check(!WaterTest::overviewLifetimeStatus(lifeSnapshot.data(), 50).available);
    check(!WaterTest::overviewTargetsAvailable(lifeSnapshot.data(), 50));
    lifeSnapshot[333] = 75;
    lifeSnapshot[334] = 6;
    lifeSnapshot[335] = 0xD5;
    const auto dn50Life = WaterTest::overviewLifetimeStatus(lifeSnapshot.data(), 50);
    check(dn50Life.available && dn50Life.countValid && dn50Life.active && dn50Life.count == 75);
    check(WaterTest::overviewTargetsAvailable(lifeSnapshot.data(), 50));
    lifeSnapshot[11] = 7;
    check(WaterTest::overviewUInt(lifeSnapshot.data() + WaterTest::overviewRecipeVersionOffset(50), 4) == 7);
    lifeSnapshot[12] = 0x41;
    lifeSnapshot[13] = 0x30;
    lifeSnapshot[22] = 0x3F;
    lifeSnapshot[23] = 0xA0;
    lifeSnapshot[38] = 0x40;
    lifeSnapshot[39] = 0xB0;
    lifeSnapshot[54] = 0x3E;
    lifeSnapshot[55] = 0x4C;
    lifeSnapshot[62] = 0xCC;
    lifeSnapshot[63] = 0xCD;
    check(WaterTest::overviewRecipeValues(lifeSnapshot.data(), 50) == WaterTest::DN25Targets{11.0, 1.25, 5.5, 0.2f});
    lifeSnapshot[441] = 0;
    check(!WaterTest::overviewLifetimeAvailable(lifeSnapshot.data()));
    const auto jobCapability = WaterTest::overviewBytes(WaterTest::OverviewLifetimeJobCapability);
    for (const int device : {25, 50, 100})
        check(WaterTest::overviewLifetimeJobId(lifeSnapshot.data(), device) == 0);
    std::memcpy(lifeSnapshot.data() + 440, jobCapability.data(), jobCapability.size());
    lifeSnapshot[262] = 0x12;
    lifeSnapshot[275] = 0x34;
    lifeSnapshot[287] = 0xAB;
    lifeSnapshot[298] = 0xCD;
    lifeSnapshot[310] = 0xAA;
    lifeSnapshot[323] = 0xDD;
    check(WaterTest::overviewLifetimeJobId(lifeSnapshot.data(), 25) == 0x12000034u);
    check(WaterTest::overviewLifetimeJobId(lifeSnapshot.data(), 50) == 0x00ABCD00u);
    check(WaterTest::overviewLifetimeJobId(lifeSnapshot.data(), 100) == 0xAA0000DDu);
    const WaterTest::OverviewLifetimeSettings lifetimeSettings{1000, 2000, 5, 120};
    std::vector<int> jobWrites;
    const auto writeJob = [&](int offset, int size, const unsigned char *bytes)
    {
        jobWrites.push_back(offset);
        if (offset == 238 || offset == 250)
            check(size == 2 && WaterTest::overviewUInt(bytes, 2) == (offset == 238 ? 0x1234u : 0xABCDu));
        if (offset == 448)
            check(size == 24 && WaterTest::overviewUInt(bytes + 16, 4) == 87 &&
                  WaterTest::overviewUInt(bytes + 20, 4) == 42);
        return true;
    };
    check(WaterTest::writeOverviewLifetimeJobRequest(25, 87, lifeTargets, lifetimeSettings, 0x1234ABCDu, 42, writeJob));
    check(jobWrites == std::vector<int>{238, 250, 448, 472, 396, 384, 392});
    jobWrites.clear();
    check(!WaterTest::writeOverviewLifetimeJobRequest(25, 87, lifeTargets, lifetimeSettings, 0x1234ABCDu, 42,
                                                      [&](int offset, int, const unsigned char *)
                                                      {
                                                          jobWrites.push_back(offset);
                                                          return offset != 250;
                                                      }));
    check(jobWrites == std::vector<int>{238, 250});
    std::cout << (failures == 0 ? "PASS: " : "FAIL: ") << checks
              << " overview topology/protocol assertions, failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}