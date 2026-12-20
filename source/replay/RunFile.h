#pragma once

#include "Input/InputManager.h"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <string>
#include <vector>

// A recorded course run that anyone can re-simulate to check it.
//
// The file stores the *inputs* a run consumed, one ActionFrame per fixed
// simulation tick, plus what the run claims happened (score, times, hits) and
// a state hash every kCheckpointInterval ticks. Verification rebuilds the
// course from scratch, feeds the frames back through the real simulation and
// compares: the claims must match exactly, and the first checkpoint that
// differs pinpoints where a tampered or desynced run went wrong.
//
// Binary layout (little-endian), format version 1:
//   "GDRUN" u8:formatVersion
//   u32:headerBytes  header JSON (UTF-8)
//   u32:frameCount   frames, each: u8 flags, then the fields the flags name
//                    (bit0 down u32 [only when it changed], bit1 pressed u32,
//                     bit2 released u32, bit3 lookX f32, bit4 lookY f32,
//                     bit5 scroll f32; bits 6-7 must be zero)
//   u64:FNV-1a of every preceding byte (catches truncation/corruption; it is
//        NOT a signature - anyone can recompute it. Trust comes from
//        re-simulation, not from the file.)
namespace game::replay
{
    using ActionFrame = eng::InputManager::ActionFrame;

    constexpr std::uint8_t kRunFormatVersion = 1;
    // Bump whenever a gameplay/physics change makes the same inputs produce a
    // different outcome; runs recorded under another version are refused.
    constexpr std::uint32_t kSimulationVersion = 1;
    constexpr double kTickRate = 120.0;
    constexpr std::uint64_t kCheckpointInterval = 60;     // every 0.5 s
    constexpr std::size_t kMaxFrames = 120u * 60u * 60u;  // one hour
    constexpr std::size_t kMaxHeaderBytes = 4u * 1024u * 1024u;

    struct DrillClaim
    {
        std::string id;
        double timeSeconds = 0.0;
        int shotsFired = 0;
        int hits = 0;
        int objectivesCompleted = 0;
        int totalObjectives = 0;
        int score = 0;

        bool operator==(const DrillClaim& o) const;
    };

    // What the run says happened. Re-simulation must reproduce every field.
    struct RunClaims
    {
        bool completed = false;          // reached the results screen
        std::uint64_t endTick = 0;       // ticks simulated (== frame count)
        std::string finalState;          // GameState name at endTick
        int drillIndex = 0;
        double runTimeSeconds = 0.0;
        int shotsFired = 0;
        int hits = 0;
        int score = 0;
        int objectiveScore = 0;
        int accuracyBonus = 0;
        int timeBonus = 0;
        std::vector<DrillClaim> drills;

        nlohmann::json ToJson() const;
        static RunClaims FromJson(const nlohmann::json& json);
        // Human-readable list of every field that differs ("score 1200 != 900").
        std::vector<std::string> Differences(const RunClaims& actual) const;
    };

    struct Checkpoint
    {
        std::uint64_t tick = 0;
        std::uint64_t hash = 0;
    };

    struct RunHeader
    {
        std::uint32_t simulationVersion = kSimulationVersion;
        double tickRate = kTickRate;
        std::uint32_t seed = 0;
        std::string courseName;
        std::string courseHash;          // CourseFingerprint of the course played
        std::string recordedAtUtc;       // ISO-8601
        std::string recorder = "player"; // "player" | "bot"
        std::vector<std::string> actions; // bit i of every frame = actions[i]
        RunClaims claims;
        std::vector<Checkpoint> checkpoints;
        nlohmann::json report = nlohmann::json::object(); // informational (aim report)

        nlohmann::json ToJson() const;
        static bool FromJson(const nlohmann::json& json, RunHeader& out, std::string* error);
    };

    struct RunFile
    {
        RunHeader header;
        std::vector<ActionFrame> frames;

        std::string Encode() const;
        static bool Decode(const std::string& bytes, RunFile& out, std::string* error);

        bool Save(const std::string& path, std::string* error) const;
        static bool Load(const std::string& path, RunFile& out, std::string* error);
    };

    // 64-bit FNV-1a; feed raw bytes, PODs or floats (by exact bit pattern,
    // with -0 folded into +0 and every NaN into one canonical value).
    class StateHasher
    {
    public:
        void Bytes(const void* data, std::size_t size);
        void U64(std::uint64_t value);
        void I32(std::int32_t value) { U64(static_cast<std::uint64_t>(static_cast<std::uint32_t>(value))); }
        void F32(float value);
        void F64(double value);
        void Str(const std::string& value);
        std::uint64_t Value() const { return m_hash; }

    private:
        std::uint64_t m_hash = 14695981039346656037ull;
    };

    std::string HashToHex(std::uint64_t hash);

    // Utility for tests and tooling: deterministic pseudo-random frames.
    std::vector<ActionFrame> MakeTestFrames(std::size_t count, std::uint32_t seed, std::size_t actionCount);
}
