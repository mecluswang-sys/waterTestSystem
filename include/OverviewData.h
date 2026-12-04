#ifndef WATERTEST_OVERVIEW_DATA_H
#define WATERTEST_OVERVIEW_DATA_H

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace WaterTest
{

    enum class OverviewKind
    {
        Pressure,
        Temperature,
        Flow,
        BallValve,
        AirValve,
        Regulator,
        Pump,
        Tank,
        Bench
    };

    enum class OverviewFlowState
    {
        Unknown,
        Stopped,
        PathReady,
        Flowing,
        Fault
    };

    inline OverviewFlowState overviewPumpPathState(bool mappingValid, bool running, bool fault,
                                                   uint8_t firstValveState, uint8_t secondValveState)
    {
        if (!mappingValid)
            return OverviewFlowState::Unknown;
        if (fault || firstValveState == 4 || secondValveState == 4)
            return OverviewFlowState::Fault;
        if (firstValveState == 0 || firstValveState == 1 || secondValveState == 0 || secondValveState == 1)
            return OverviewFlowState::Unknown;
        if (!running || firstValveState == 2 || secondValveState == 2)
            return OverviewFlowState::Stopped;
        return firstValveState == 3 && secondValveState == 3
                   ? OverviewFlowState::PathReady
                   : OverviewFlowState::Unknown;
    }

    inline OverviewFlowState overviewMeasuredFlowState(bool valid, uint8_t errorCode, double flowM3h)
    {
        if (errorCode == 7)
            return OverviewFlowState::Fault;
        if (!valid || !std::isfinite(flowM3h) || flowM3h < 0.0)
            return OverviewFlowState::Unknown;
        return flowM3h > 0.01 ? OverviewFlowState::Flowing : OverviewFlowState::Stopped;
    }

    inline OverviewFlowState overviewBranchFlowState(bool snapshotValid, uint8_t errorCode,
                                                     double flowM3h,
                                                     const uint8_t *valveStates,
                                                     const uint8_t *valveFaults,
                                                     int valveCount)
    {
        if (!snapshotValid || !valveStates || !valveFaults || valveCount <= 0)
            return OverviewFlowState::Unknown;
        for (int index = 0; index < valveCount; ++index)
            if (valveStates[index] == 4 || valveFaults[index] != 0)
                return OverviewFlowState::Fault;
        if (errorCode == 7)
            return OverviewFlowState::Fault;
        for (int index = 0; index < valveCount; ++index)
            if (valveStates[index] == 2)
                return flowM3h > 0.01 ? OverviewFlowState::Fault : OverviewFlowState::Stopped;
        for (int index = 0; index < valveCount; ++index)
            if (valveStates[index] != 3)
                return OverviewFlowState::Unknown;
        return overviewMeasuredFlowState(errorCode == 0, errorCode, flowM3h);
    }

    inline OverviewFlowState overviewSharedFlowState(const OverviewFlowState *pumpPaths, int pumpCount,
                                                     const OverviewFlowState *branches, int branchCount)
    {
        if (!pumpPaths || pumpCount <= 0 || !branches || branchCount <= 0)
            return OverviewFlowState::Unknown;
        for (int index = 0; index < branchCount; ++index)
            if (branches[index] == OverviewFlowState::Flowing)
                return OverviewFlowState::Flowing;
        for (int index = 0; index < pumpCount; ++index)
            if (pumpPaths[index] == OverviewFlowState::PathReady)
                return OverviewFlowState::PathReady;
        for (int index = 0; index < pumpCount; ++index)
            if (pumpPaths[index] == OverviewFlowState::Unknown)
                return OverviewFlowState::Unknown;
        for (int index = 0; index < branchCount; ++index)
            if (branches[index] == OverviewFlowState::Unknown)
                return OverviewFlowState::Unknown;
        for (int index = 0; index < pumpCount; ++index)
            if (pumpPaths[index] == OverviewFlowState::Fault)
                return OverviewFlowState::Fault;
        for (int index = 0; index < branchCount; ++index)
            if (branches[index] == OverviewFlowState::Fault)
                return OverviewFlowState::Fault;
        return OverviewFlowState::Stopped;
    }

    constexpr int OverviewBufferSize = 512;
    constexpr int OverviewRequestOffset = 384;
    constexpr int OverviewAckOffset = 400;

    inline int overviewGroup(OverviewKind kind, int number)
    {
        if (kind == OverviewKind::BallValve)
        {
            if (number < 1 || number > 15)
                return -1;
            return number <= 5 ? 0 : number <= 8 ? 1
                                 : number <= 11  ? 2
                                                 : 3;
        }
        if (kind == OverviewKind::Regulator)
        {
            if (number < 1 || number > 7)
                return -1;
            return number / 2;
        }
        if (kind == OverviewKind::Pump)
            return number >= 1 && number <= 2 ? 0 : -1;
        if (kind == OverviewKind::AirValve)
        {
            if (number < 1 || number > 3)
                return -1;
            return number;
        }
        if (kind == OverviewKind::Bench)
            return number == 25 ? 1 : number == 50 ? 2
                                  : number == 100  ? 3
                                                   : -1;
        return -1;
    }

    inline int overviewBenchStatusOffset(int number)
    {
        return number == 25 ? 367 : number == 50 ? 369
                                : number == 100  ? 370
                                                 : -1;
    }

    inline bool overviewBenchInterfaceAvailable(const unsigned char *raw, int number)
    {
        return number == 25 ? raw[366] == 0xD1
                            : (number == 50 || number == 100) && raw[368] == 0xD2;
    }

    struct OverviewDevice
    {
        std::string key;
        std::string label;
        OverviewKind kind;
        int number;
    };

    inline std::vector<OverviewDevice> overviewBranch(int branch)
    {
        if (branch < 0 || branch > 2)
            return {};
        const int firstBall = 6 + branch * 3;
        const int firstPressure = 4 + branch * 5;
        const int firstRegulator = 2 + branch * 2;
        std::vector<OverviewDevice> devices;
        auto add = [&devices](OverviewKind kind, const std::string &prefix, int number)
        {
            devices.push_back({prefix + std::to_string(number), prefix + std::to_string(number), kind, number});
        };
        add(OverviewKind::BallValve, "S", firstBall);
        add(OverviewKind::Pressure, "P", firstPressure);
        add(OverviewKind::BallValve, "S", firstBall + 1);
        if (branch < 2)
            add(OverviewKind::AirValve, "A", branch + 1);
        add(OverviewKind::Pressure, "P", firstPressure + 1);
        add(OverviewKind::Regulator, "T", firstRegulator);
        add(OverviewKind::Temperature, "TEMP", 21 + branch);
        add(OverviewKind::Flow, "FLOW", 25 + branch);
        add(OverviewKind::Pressure, "P", firstPressure + 2);
        add(OverviewKind::Pressure, "P", firstPressure + 3);
        if (branch == 2)
        {
            add(OverviewKind::BallValve, "S", 14);
            add(OverviewKind::AirValve, "A", 3);
        }
        add(OverviewKind::Bench, "DN", std::array<int, 3>{25, 50, 100}[branch]);
        add(OverviewKind::Pressure, "P", firstPressure + 4);
        add(OverviewKind::Regulator, "T", firstRegulator + 1);
        add(OverviewKind::BallValve, "S", branch == 2 ? 15 : firstBall + 2);
        return devices;
    }

    inline float overviewReal(const unsigned char *bytes)
    {
        const uint32_t bits = (uint32_t(bytes[0]) << 24) | (uint32_t(bytes[1]) << 16) |
                              (uint32_t(bytes[2]) << 8) | uint32_t(bytes[3]);
        float value;
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    }

    inline uint32_t overviewUInt(const unsigned char *bytes, int size)
    {
        uint32_t value = 0;
        for (int index = 0; index < size; ++index)
            value = (value << 8) | bytes[index];
        return value;
    }

    inline std::array<unsigned char, 4> overviewBytes(uint32_t value)
    {
        return {static_cast<unsigned char>(value >> 24), static_cast<unsigned char>(value >> 16),
                static_cast<unsigned char>(value >> 8), static_cast<unsigned char>(value)};
    }

    inline bool overviewCommandValid(int operation, int device, double value)
    {
        if (!std::isfinite(value))
            return false;
        if (operation == 1)
            return device >= 1 && device <= 15 &&
                   (value == 0.0 || value == 1.0 || value == 2.0);
        if (operation == 2)
            return device >= 1 && device <= 15 && value == 0.0;
        if (operation == 3)
            return device >= 1 && device <= 7 && value >= 0.0 && value <= 100.0;
        if (operation == 4)
            return device >= 1 && device <= 2 && (value == 0.0 || value == 1.0);
        if (operation == 5)
            return device >= 1 && device <= 2 && value >= 0.0 && value <= 50.0;
        if (operation == 6)
            return device >= 1 && device <= 3 && (value == 0.0 || value == 1.0);
        if (operation == 7)
            return (device == 25 || device == 50 || device == 100) && (value == 0.0 || value == 1.0);
        if (operation == 8)
            return device == 2 && value >= 0.5 && value <= 25.0;
        return false;
    }

    inline int overviewPumpFrequencyRaw(double frequencyHz)
    {
        if (!overviewCommandValid(5, 1, frequencyHz))
            return -1;
        return static_cast<int>(frequencyHz * 27648.0 / 50.0 + 0.5);
    }

    inline double overviewPumpFrequencyHz(int raw)
    {
        if (raw < 0 || raw > 27648)
            return -1.0;
        return static_cast<double>(raw) * 50.0 / 27648.0;
    }

    inline uint8_t overviewPumpStateBits(bool stateA, bool stateB)
    {
        return static_cast<uint8_t>((stateA ? 1u : 0u) | (stateB ? 2u : 0u));
    }

    inline bool overviewSnapshotValid(const unsigned char *bytes, std::size_t size,
                                      uint32_t before, uint32_t after)
    {
        return size == OverviewBufferSize && overviewUInt(bytes, 2) == 1 &&
               before == after && (before & 1u) == 0 &&
               overviewUInt(bytes + 4, 4) == before && overviewUInt(bytes + 508, 4) == before;
    }

    inline std::array<unsigned char, 12> overviewRequest(int operation, int device,
                                                         float value, uint32_t sequence)
    {
        std::array<unsigned char, 12> bytes{};
        if (!overviewCommandValid(operation, device, value))
            return bytes;
        bytes[1] = 1;
        bytes[2] = static_cast<unsigned char>(operation);
        bytes[3] = static_cast<unsigned char>(device);
        uint32_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        const auto valueBytes = overviewBytes(bits);
        const auto sequenceBytes = overviewBytes(sequence);
        for (int index = 0; index < 4; ++index)
        {
            bytes[4 + index] = valueBytes[index];
            bytes[8 + index] = sequenceBytes[index];
        }
        return bytes;
    }
}
#endif