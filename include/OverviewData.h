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
        if (operation == 9)
            return (device == 25 || device == 50 || device == 100) && value == 0.0;
        if (operation == 10)
            return (device == 25 || device == 50 || device == 100) && (value == 0.0 || value == 1.0);
        if (operation == 11)
            return (device == 1 || device == 25 || device == 50 || device == 100) && value >= 0.5 && value <= 25.0;
        if (operation == 12)
            return device == 2 && value == 0.0;
        if (operation == 13)
            return (device == 25 || device == 50 || device == 100) && value == 0.0;
        return false;
    }

    // DN100 寿命测试：配方型号标识由 PC 用 FNV-1a 计算并随参数一并下发。
    inline uint32_t overviewRecipeIdentity(const std::string &model)
    {
        uint32_t hash = 2166136261u;
        for (const unsigned char value : model)
        {
            hash ^= static_cast<uint32_t>(value);
            hash *= 16777619u;
        }
        return hash == 0 ? 1u : hash;
    }

    struct OverviewAutoTestIndex
    {
        int line = 0;
        uint32_t runId = 0;
        int state = 0;
        int subStep = 0;
        int result = 0;

        bool hasFinalResult() const
        {
            return subStep == 90 && state >= 14 && state <= 17 &&
                   (result == state - 13 || (state == 17 && result == 2));
        }
    };

    inline OverviewAutoTestIndex overviewAutoTestIndex(const unsigned char *raw)
    {
        if (!raw || raw[406] != 0xA5)
            return {};
        const int line = raw[407] == 0xD1 ? 25 : raw[407] == 0xD2 ? raw[415]
                                                                  : 0;
        if (line != 25 && line != 50 && line != 100)
            return {};
        return {line, overviewUInt(raw + 408, 4), raw[412], raw[413], raw[414]};
    }

    constexpr uint32_t OverviewLifetimeCapability = 0x4C463032u;
    constexpr uint32_t OverviewLifetimeJobCapability = 0x4C463033u;
    using OverviewLifetimeSettings = std::array<uint32_t, 4>;
    constexpr int OverviewLifetimeStatusOffset = 440;
    constexpr int OverviewLifetimeIdentityOffset = 468;
    constexpr int OverviewLifetimeStateOffset = 504;

    inline bool overviewLifetimeAvailable(const unsigned char *raw)
    {
        const auto capability = overviewUInt(raw + OverviewLifetimeStatusOffset, 4);
        return capability == OverviewLifetimeCapability || capability == OverviewLifetimeJobCapability;
    }

    inline uint32_t overviewLifetimeJobId(const unsigned char *raw, int device)
    {
        if (overviewUInt(raw + OverviewLifetimeStatusOffset, 4) != OverviewLifetimeJobCapability)
            return 0;
        const int offset = device == 25 ? 262 : device == 50 ? 286
                                            : device == 100  ? 310
                                                             : -1;
        if (offset < 0)
            return 0;
        return (overviewUInt(raw + offset, 2) << 16) | overviewUInt(raw + offset + 12, 2);
    }

    struct OverviewLifetimeStatus
    {
        bool available = false;
        bool awaitingDecision = false;
        bool countValid = false;
        bool active = false;
        uint32_t count = 0;
    };

    inline OverviewLifetimeStatus overviewLifetimeStatus(const unsigned char *raw, int device)
    {
        if (device == 100)
            return {overviewLifetimeAvailable(raw), raw[504] != 0, raw[505] != 0,
                    raw[506] != 0, overviewUInt(raw + 444, 4)};

        const int offset = device == 25 ? 324 : device == 50 ? 330
                                                             : -1;
        if (offset < 0 || raw[offset + 5] != 0xD5)
            return {};
        const auto flags = raw[offset + 4];
        return {true, (flags & 1u) != 0, (flags & 2u) != 0,
                (flags & 4u) != 0, overviewUInt(raw + offset, 4)};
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

    using DN25Targets = std::array<double, 4>;

    constexpr int OverviewMeasureCapabilityOffset = 512;
    constexpr uint32_t OverviewMeasureCapability = 0x4D535201u;
    constexpr int OverviewMeasureRequestOffset = 516;

    struct OverviewMeasureSettings
    {
        uint32_t proofMs;
        float proofDropMax;
        uint32_t highLeakMs;
        uint32_t lowLeakMs;
        float lowLimit;
    };

    template <class Write>
    bool writeOverviewMeasureSettings(uint32_t sequence, const OverviewMeasureSettings &measure, Write write)
    {
        uint32_t proofLimitBits, lowLimitBits;
        std::memcpy(&proofLimitBits, &measure.proofDropMax, sizeof(proofLimitBits));
        std::memcpy(&lowLimitBits, &measure.lowLimit, sizeof(lowLimitBits));
        const uint32_t words[]{sequence, measure.proofMs, proofLimitBits, measure.highLeakMs, measure.lowLeakMs, lowLimitBits};
        std::array<unsigned char, 24> payload{};
        for (size_t index = 0; index < std::size(words); ++index)
        {
            const auto bytes = overviewBytes(words[index]);
            std::memcpy(payload.data() + index * 4, bytes.data(), 4);
        }
        return write(OverviewMeasureRequestOffset, static_cast<int>(payload.size()), payload.data());
    }

    inline bool dn25TargetsAvailable(const unsigned char *raw)
    {
        return overviewUInt(raw + 416, 4) == 0x44323502u;
    }

    inline bool dn100TargetsAvailable(const unsigned char *raw)
    {
        return overviewUInt(raw + 480, 4) == 0x44313030u;
    }

    inline int overviewRecipeVersionOffset(int device)
    {
        return device == 25 ? 420 : device == 50 ? 8
                                : device == 100  ? 484
                                                 : -1;
    }

    inline int overviewRecipeValuesOffset(int device)
    {
        return device == 25 ? 424 : device == 100 ? 488
                                                  : -1;
    }

    inline bool overviewTargetsAvailable(const unsigned char *raw, int device)
    {
        return device == 25 ? dn25TargetsAvailable(raw) : device == 50 ? raw[335] == 0xD5
                                                      : device == 100  ? dn100TargetsAvailable(raw)
                                                                       : false;
    }

    inline DN25Targets overviewRecipeValues(const unsigned char *raw, int device)
    {
        if (device == 50)
        {
            DN25Targets targets{overviewReal(raw + 12)};
            for (int index = 1; index < 4; ++index)
            {
                const int offset = 22 + (index - 1) * 16;
                const unsigned char bytes[]{raw[offset], raw[offset + 1], raw[offset + 8], raw[offset + 9]};
                targets[index] = overviewReal(bytes);
            }
            return targets;
        }
        const int offset = overviewRecipeValuesOffset(device);
        if (offset < 0)
            return {};
        return {overviewReal(raw + offset), overviewReal(raw + offset + 4),
                overviewReal(raw + offset + 8), overviewReal(raw + offset + 12)};
    }

    inline bool dn25TargetsValid(const DN25Targets &targets)
    {
        for (int index = 0; index < 3; ++index)
            if (!std::isfinite(targets[index]) || !(targets[index] >= 0.5 && targets[index] <= 25.0))
                return false;
        return std::isfinite(targets[3]) && targets[3] >= 0.0 && targets[3] <= 25.0;
    }

    inline bool overviewTargetsValid(int, const DN25Targets &targets)
    {
        return std::isfinite(targets[0]) && targets[0] >= 0.5 && targets[0] <= 25.0 &&
               std::isfinite(targets[1]) && targets[1] >= 0.5 && targets[1] <= 25.0 &&
               std::isfinite(targets[3]) && targets[3] >= 0.0 && targets[3] <= 25.0;
    }

    template <class Write>
    bool writeOverviewRequest(int operation, int device, float value, uint32_t sequence,
                              const DN25Targets *targets, Write write, uint32_t recipeIdentity = 0,
                              const OverviewLifetimeSettings *lifetime = nullptr)
    {
        if (!overviewCommandValid(operation, device, value) || (operation == 9) != (targets != nullptr))
            return false;
        if (targets)
        {
            if (!overviewTargetsValid(device, *targets))
                return false;
            std::array<unsigned char, 24> payload{};
            for (int index = 0; index < 4; ++index)
            {
                const float pressure = index == 2 ? 0.0f : static_cast<float>((*targets)[index]);
                uint32_t bits;
                std::memcpy(&bits, &pressure, sizeof(bits));
                const auto bytes = overviewBytes(bits);
                std::memcpy(payload.data() + index * 4, bytes.data(), 4);
            }
            const auto tag = overviewBytes(sequence);
            std::memcpy(payload.data() + 16, tag.data(), 4);
            const auto identity = overviewBytes(recipeIdentity);
            std::memcpy(payload.data() + 20, identity.data(), 4);
            if (!write(448, 24, payload.data()))
                return false;
        }
        auto request = overviewRequest(operation, device, value, sequence);
        if (lifetime)
        {
            const auto energized = overviewBytes((*lifetime)[0]);
            const auto interval = overviewBytes((*lifetime)[1]);
            const auto flowEvery = overviewBytes((*lifetime)[2]);
            const auto target = overviewBytes((*lifetime)[3]);
            std::memcpy(request.data() + 4, energized.data(), 4);
            std::array<unsigned char, 8> extra{};
            std::memcpy(extra.data(), interval.data(), 4);
            std::memcpy(extra.data() + 4, flowEvery.data(), 4);
            if (!write(472, 8, extra.data()) || !write(396, 4, target.data()))
                return false;
        }
        return write(OverviewRequestOffset, 8, request.data()) &&
               write(OverviewRequestOffset + 8, 4, request.data() + 8);
    }

    template <class Write>
    bool writeOverviewLifetimeJobRequest(int device, uint32_t sequence, const DN25Targets &targets,
                                         const OverviewLifetimeSettings &lifetime, uint32_t jobId,
                                         uint32_t startingCount, Write write)
    {
        if (jobId == 0)
            return false;
        const auto job = overviewBytes(jobId);
        return writeOverviewRequest(9, device, 0, sequence, &targets, [&](int offset, int size, const unsigned char *bytes)
                                    {
                                        if (offset == 448 && (!write(238, 2, job.data()) ||
                                                              !write(250, 2, job.data() + 2)))
                                            return false;
                                        return write(offset, size, bytes); }, startingCount, &lifetime);
    }
}
#endif