#include "replay/RunFile.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <random>
#include <sstream>

namespace game::replay
{
    namespace
    {
        constexpr char kMagic[5] = { 'G', 'D', 'R', 'U', 'N' };

        enum FrameFlag : std::uint8_t
        {
            kDownChanged = 1u << 0,
            kPressed = 1u << 1,
            kReleased = 1u << 2,
            kLookX = 1u << 3,
            kLookY = 1u << 4,
            kScroll = 1u << 5,
            kKnownFlags = 0x3F,
        };

        void PutU8(std::string& out, std::uint8_t v) { out.push_back(static_cast<char>(v)); }
        void PutU32(std::string& out, std::uint32_t v)
        {
            for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
        }
        void PutU64(std::string& out, std::uint64_t v)
        {
            for (int i = 0; i < 8; ++i) out.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
        }
        void PutF32(std::string& out, float f)
        {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &f, sizeof(bits));
            PutU32(out, bits);
        }

        // Bounds-checked little-endian reader.
        struct Reader
        {
            const std::string& data;
            std::size_t pos = 0;

            bool Need(std::size_t n) const { return pos <= data.size() && data.size() - pos >= n; }
            bool U8(std::uint8_t& v)
            {
                if (!Need(1)) return false;
                v = static_cast<std::uint8_t>(data[pos++]);
                return true;
            }
            bool U32(std::uint32_t& v)
            {
                if (!Need(4)) return false;
                v = 0;
                for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(static_cast<std::uint8_t>(data[pos++])) << (8 * i);
                return true;
            }
            bool U64(std::uint64_t& v)
            {
                if (!Need(8)) return false;
                v = 0;
                for (int i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(static_cast<std::uint8_t>(data[pos++])) << (8 * i);
                return true;
            }
            bool F32(float& f)
            {
                std::uint32_t bits = 0;
                if (!U32(bits)) return false;
                std::memcpy(&f, &bits, sizeof(f));
                return std::isfinite(f);
            }
        };

        std::uint64_t Fnv(const char* data, std::size_t size)
        {
            StateHasher h;
            h.Bytes(data, size);
            return h.Value();
        }

        bool Fail(std::string* error, const std::string& message)
        {
            if (error) *error = message;
            return false;
        }

        std::string FormatNumber(double v)
        {
            std::ostringstream s;
            s << std::setprecision(std::numeric_limits<double>::max_digits10) << v;
            return s.str();
        }
    }

    // ---------------------------------------------------------------- hashing
    void StateHasher::Bytes(const void* data, std::size_t size)
    {
        const auto* p = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < size; ++i)
        {
            m_hash ^= p[i];
            m_hash *= 1099511628211ull;
        }
    }

    void StateHasher::U64(std::uint64_t value)
    {
        unsigned char bytes[8];
        for (int i = 0; i < 8; ++i) bytes[i] = static_cast<unsigned char>((value >> (8 * i)) & 0xFF);
        Bytes(bytes, sizeof(bytes));
    }

    void StateHasher::F32(float value)
    {
        if (value == 0.0f) value = 0.0f;                    // -0 -> +0
        if (std::isnan(value)) value = std::numeric_limits<float>::quiet_NaN();
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        U64(bits);
    }

    void StateHasher::F64(double value)
    {
        if (value == 0.0) value = 0.0;
        if (std::isnan(value)) value = std::numeric_limits<double>::quiet_NaN();
        std::uint64_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        U64(bits);
    }

    void StateHasher::Str(const std::string& value)
    {
        U64(value.size());
        Bytes(value.data(), value.size());
    }

    std::string HashToHex(std::uint64_t hash)
    {
        std::ostringstream s;
        s << std::hex << std::setw(16) << std::setfill('0') << hash;
        return s.str();
    }

    // ----------------------------------------------------------------- claims
    bool DrillClaim::operator==(const DrillClaim& o) const
    {
        return id == o.id && timeSeconds == o.timeSeconds && shotsFired == o.shotsFired &&
               hits == o.hits && objectivesCompleted == o.objectivesCompleted &&
               totalObjectives == o.totalObjectives && score == o.score;
    }

    nlohmann::json RunClaims::ToJson() const
    {
        nlohmann::json drillArray = nlohmann::json::array();
        for (const auto& d : drills)
        {
            drillArray.push_back({
                { "id", d.id }, { "timeSeconds", d.timeSeconds }, { "shotsFired", d.shotsFired },
                { "hits", d.hits }, { "objectivesCompleted", d.objectivesCompleted },
                { "totalObjectives", d.totalObjectives }, { "score", d.score } });
        }
        return {
            { "completed", completed }, { "endTick", endTick }, { "finalState", finalState },
            { "drillIndex", drillIndex }, { "runTimeSeconds", runTimeSeconds },
            { "shotsFired", shotsFired }, { "hits", hits }, { "score", score },
            { "objectiveScore", objectiveScore }, { "accuracyBonus", accuracyBonus },
            { "timeBonus", timeBonus }, { "drills", drillArray } };
    }

    RunClaims RunClaims::FromJson(const nlohmann::json& json)
    {
        RunClaims c;
        c.completed = json.value("completed", false);
        c.endTick = json.value("endTick", std::uint64_t{ 0 });
        c.finalState = json.value("finalState", std::string());
        c.drillIndex = json.value("drillIndex", 0);
        c.runTimeSeconds = json.value("runTimeSeconds", 0.0);
        c.shotsFired = json.value("shotsFired", 0);
        c.hits = json.value("hits", 0);
        c.score = json.value("score", 0);
        c.objectiveScore = json.value("objectiveScore", 0);
        c.accuracyBonus = json.value("accuracyBonus", 0);
        c.timeBonus = json.value("timeBonus", 0);
        if (json.contains("drills") && json["drills"].is_array())
        {
            for (const auto& d : json["drills"])
            {
                DrillClaim claim;
                claim.id = d.value("id", std::string());
                claim.timeSeconds = d.value("timeSeconds", 0.0);
                claim.shotsFired = d.value("shotsFired", 0);
                claim.hits = d.value("hits", 0);
                claim.objectivesCompleted = d.value("objectivesCompleted", 0);
                claim.totalObjectives = d.value("totalObjectives", 0);
                claim.score = d.value("score", 0);
                c.drills.push_back(claim);
            }
        }
        return c;
    }

    std::vector<std::string> RunClaims::Differences(const RunClaims& actual) const
    {
        std::vector<std::string> out;
        auto cmp = [&out](const std::string& name, const std::string& claimed, const std::string& real)
        {
            if (claimed != real) out.push_back(name + ": claimed " + claimed + ", simulated " + real);
        };
        cmp("completed", completed ? "yes" : "no", actual.completed ? "yes" : "no");
        cmp("endTick", std::to_string(endTick), std::to_string(actual.endTick));
        cmp("finalState", finalState, actual.finalState);
        cmp("drillIndex", std::to_string(drillIndex), std::to_string(actual.drillIndex));
        cmp("runTimeSeconds", FormatNumber(runTimeSeconds), FormatNumber(actual.runTimeSeconds));
        cmp("shotsFired", std::to_string(shotsFired), std::to_string(actual.shotsFired));
        cmp("hits", std::to_string(hits), std::to_string(actual.hits));
        cmp("score", std::to_string(score), std::to_string(actual.score));
        cmp("objectiveScore", std::to_string(objectiveScore), std::to_string(actual.objectiveScore));
        cmp("accuracyBonus", std::to_string(accuracyBonus), std::to_string(actual.accuracyBonus));
        cmp("timeBonus", std::to_string(timeBonus), std::to_string(actual.timeBonus));
        cmp("drillCount", std::to_string(drills.size()), std::to_string(actual.drills.size()));
        for (std::size_t i = 0; i < drills.size() && i < actual.drills.size(); ++i)
        {
            const auto& a = drills[i];
            const auto& b = actual.drills[i];
            const std::string p = "drill[" + std::to_string(i) + "].";
            cmp(p + "id", a.id, b.id);
            cmp(p + "timeSeconds", FormatNumber(a.timeSeconds), FormatNumber(b.timeSeconds));
            cmp(p + "shotsFired", std::to_string(a.shotsFired), std::to_string(b.shotsFired));
            cmp(p + "hits", std::to_string(a.hits), std::to_string(b.hits));
            cmp(p + "objectivesCompleted", std::to_string(a.objectivesCompleted), std::to_string(b.objectivesCompleted));
            cmp(p + "score", std::to_string(a.score), std::to_string(b.score));
        }
        return out;
    }

    // ----------------------------------------------------------------- header
    nlohmann::json RunHeader::ToJson() const
    {
        nlohmann::json cps = nlohmann::json::array();
        for (const auto& c : checkpoints)
        {
            cps.push_back({ c.tick, HashToHex(c.hash) });
        }
        return {
            { "simulationVersion", simulationVersion }, { "tickRate", tickRate }, { "seed", seed },
            { "courseName", courseName }, { "courseHash", courseHash },
            { "recordedAtUtc", recordedAtUtc }, { "recorder", recorder },
            { "actions", actions }, { "claims", claims.ToJson() },
            { "checkpoints", cps }, { "report", report } };
    }

    bool RunHeader::FromJson(const nlohmann::json& json, RunHeader& out, std::string* error)
    {
        try
        {
            if (!json.is_object())
            {
                return Fail(error, "run header is not a JSON object");
            }
            RunHeader h;
            h.simulationVersion = json.at("simulationVersion").get<std::uint32_t>();
            h.tickRate = json.at("tickRate").get<double>();
            h.seed = json.at("seed").get<std::uint32_t>();
            h.courseName = json.value("courseName", std::string());
            h.courseHash = json.at("courseHash").get<std::string>();
            h.recordedAtUtc = json.value("recordedAtUtc", std::string());
            h.recorder = json.value("recorder", std::string("player"));
            h.actions = json.at("actions").get<std::vector<std::string>>();
            h.claims = RunClaims::FromJson(json.at("claims"));
            if (json.contains("report") && json["report"].is_object())
            {
                h.report = json["report"];
            }
            for (const auto& c : json.at("checkpoints"))
            {
                if (!c.is_array() || c.size() != 2)
                {
                    return Fail(error, "malformed checkpoint entry");
                }
                Checkpoint cp;
                cp.tick = c[0].get<std::uint64_t>();
                cp.hash = std::stoull(c[1].get<std::string>(), nullptr, 16);
                h.checkpoints.push_back(cp);
            }
            if (!(h.tickRate > 0.0) || !std::isfinite(h.tickRate))
            {
                return Fail(error, "invalid tick rate");
            }
            if (h.actions.empty() || h.actions.size() > eng::InputManager::kMaxFrameActions)
            {
                return Fail(error, "action table must have 1.." +
                    std::to_string(eng::InputManager::kMaxFrameActions) + " entries");
            }
            out = std::move(h);
            return true;
        }
        catch (const std::exception& e)
        {
            return Fail(error, std::string("malformed run header: ") + e.what());
        }
    }

    // ------------------------------------------------------------------- file
    std::string RunFile::Encode() const
    {
        std::string out(kMagic, kMagic + 5);
        PutU8(out, kRunFormatVersion);
        const std::string headerText = header.ToJson().dump();
        PutU32(out, static_cast<std::uint32_t>(headerText.size()));
        out += headerText;
        PutU32(out, static_cast<std::uint32_t>(frames.size()));

        std::uint32_t lastDown = 0;
        for (const auto& f : frames)
        {
            std::uint8_t flags = 0;
            if (f.down != lastDown) flags |= kDownChanged;
            if (f.pressed) flags |= kPressed;
            if (f.released) flags |= kReleased;
            if (f.lookX != 0.0f) flags |= kLookX;
            if (f.lookY != 0.0f) flags |= kLookY;
            if (f.scroll != 0.0f) flags |= kScroll;
            PutU8(out, flags);
            if (flags & kDownChanged) PutU32(out, f.down);
            if (flags & kPressed) PutU32(out, f.pressed);
            if (flags & kReleased) PutU32(out, f.released);
            if (flags & kLookX) PutF32(out, f.lookX);
            if (flags & kLookY) PutF32(out, f.lookY);
            if (flags & kScroll) PutF32(out, f.scroll);
            lastDown = f.down;
        }
        PutU64(out, Fnv(out.data(), out.size()));
        return out;
    }

    bool RunFile::Decode(const std::string& bytes, RunFile& out, std::string* error)
    {
        if (bytes.size() < 5 + 1 + 4 + 4 + 8 || std::memcmp(bytes.data(), kMagic, 5) != 0)
        {
            return Fail(error, "not a GD-Engine run file");
        }
        const std::size_t body = bytes.size() - 8;
        Reader tail{ bytes, body };
        std::uint64_t checksum = 0;
        tail.U64(checksum);
        if (checksum != Fnv(bytes.data(), body))
        {
            return Fail(error, "run file is truncated or corrupted (checksum mismatch)");
        }

        const std::string payload = bytes.substr(0, body);
        Reader r{ payload, 5 };
        std::uint8_t version = 0;
        r.U8(version);
        if (version != kRunFormatVersion)
        {
            return Fail(error, "unsupported run format version " + std::to_string(version));
        }
        std::uint32_t headerBytes = 0;
        if (!r.U32(headerBytes) || headerBytes > kMaxHeaderBytes || !r.Need(headerBytes))
        {
            return Fail(error, "run header length is invalid");
        }
        RunFile file;
        try
        {
            const auto json = nlohmann::json::parse(payload.substr(r.pos, headerBytes));
            if (!RunHeader::FromJson(json, file.header, error))
            {
                return false;
            }
        }
        catch (const std::exception& e)
        {
            return Fail(error, std::string("run header is not valid JSON: ") + e.what());
        }
        r.pos += headerBytes;

        std::uint32_t count = 0;
        if (!r.U32(count) || count > kMaxFrames)
        {
            return Fail(error, "frame count is invalid");
        }
        const std::uint32_t validBits = file.header.actions.size() >= 32
            ? 0xFFFFFFFFu : ((1u << file.header.actions.size()) - 1u);
        file.frames.reserve(count);
        std::uint32_t down = 0;
        for (std::uint32_t i = 0; i < count; ++i)
        {
            ActionFrame f;
            std::uint8_t flags = 0;
            if (!r.U8(flags) || (flags & ~kKnownFlags))
            {
                return Fail(error, "frame " + std::to_string(i) + " is malformed");
            }
            bool ok = true;
            if (flags & kDownChanged) ok = ok && r.U32(down);
            f.down = down;
            if (flags & kPressed) ok = ok && r.U32(f.pressed);
            if (flags & kReleased) ok = ok && r.U32(f.released);
            if (flags & kLookX) ok = ok && r.F32(f.lookX);
            if (flags & kLookY) ok = ok && r.F32(f.lookY);
            if (flags & kScroll) ok = ok && r.F32(f.scroll);
            if (!ok || ((f.down | f.pressed | f.released) & ~validBits))
            {
                return Fail(error, "frame " + std::to_string(i) + " is malformed");
            }
            file.frames.push_back(f);
        }
        if (r.pos != payload.size())
        {
            return Fail(error, "unexpected bytes after the last frame");
        }
        out = std::move(file);
        return true;
    }

    bool RunFile::Save(const std::string& path, std::string* error) const
    {
        const std::string bytes = Encode();
        const std::string temp = path + ".tmp";
        {
            std::ofstream file(temp, std::ios::binary | std::ios::trunc);
            if (!file)
            {
                return Fail(error, "cannot write " + temp);
            }
            file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            if (!file)
            {
                return Fail(error, "write failed for " + temp);
            }
        }
        std::remove(path.c_str());
        if (std::rename(temp.c_str(), path.c_str()) != 0)
        {
            return Fail(error, "cannot move " + temp + " to " + path);
        }
        return true;
    }

    bool RunFile::Load(const std::string& path, RunFile& out, std::string* error)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return Fail(error, "cannot open " + path);
        }
        std::ostringstream buffer;
        buffer << file.rdbuf();
        return Decode(buffer.str(), out, error);
    }

    std::vector<ActionFrame> MakeTestFrames(std::size_t count, std::uint32_t seed, std::size_t actionCount)
    {
        std::mt19937 rng(seed);
        const std::uint32_t mask = actionCount >= 32 ? 0xFFFFFFFFu : ((1u << actionCount) - 1u);
        std::vector<ActionFrame> frames(count);
        std::uint32_t down = 0;
        for (auto& f : frames)
        {
            if (rng() % 8 == 0)
            {
                const std::uint32_t next = static_cast<std::uint32_t>(rng()) & mask;
                f.pressed = next & ~down;
                f.released = down & ~next;
                down = next;
            }
            f.down = down;
            if (rng() % 3 != 0)
            {
                f.lookX = static_cast<float>(static_cast<int>(rng() % 41) - 20) * 0.5f;
                f.lookY = static_cast<float>(static_cast<int>(rng() % 21) - 10) * 0.25f;
            }
            if (rng() % 50 == 0) f.scroll = (rng() % 2) ? 1.0f : -1.0f;
        }
        return frames;
    }
}
