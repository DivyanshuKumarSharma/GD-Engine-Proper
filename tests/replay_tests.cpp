// Run files, action frames and the simulation clock (no window / OpenGL).
//
// The end-to-end guarantee - a recorded run re-simulates to the same result,
// and tampered runs are rejected - is covered by the run_* ctest entries that
// drive the real game. These tests pin down the pieces it is built from.

#include "replay/RunFile.h"
#include "util/Stopwatch.h"

#include <eng.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <limits>
#include <string>

namespace
{
    int g_checks = 0;
    int g_failures = 0;

    void Check(bool condition, const char* expr, const char* file, int line)
    {
        ++g_checks;
        if (!condition)
        {
            ++g_failures;
            std::cerr << "FAIL " << file << ':' << line << "  " << expr << '\n';
        }
    }

#define CHECK(cond) Check((cond), #cond, __FILE__, __LINE__)

    using namespace game::replay;

    constexpr int kKeyW = 87;        // GLFW_KEY_W
    constexpr int kMouseLeft = 0;    // GLFW_MOUSE_BUTTON_LEFT

    RunFile SampleRun(std::size_t frameCount = 4000)
    {
        RunFile run;
        run.header.seed = 1234567u;
        run.header.courseName = "Unit Course";
        run.header.courseHash = "00ff00ff00ff00ff";
        run.header.recordedAtUtc = "2026-12-04T10:00:00Z";
        run.header.recorder = "bot";
        run.header.actions = { "Confirm", "Fire", "Jump", "MoveBackward", "MoveForward", "MoveLeft",
                               "MoveRight", "Pause", "Reload", "WeaponNext", "WeaponPrev", "WeaponSlot1" };
        run.frames = MakeTestFrames(frameCount, 42u, run.header.actions.size());
        run.header.claims.completed = true;
        run.header.claims.endTick = frameCount;
        run.header.claims.finalState = "RunComplete";
        run.header.claims.drillIndex = 2;
        run.header.claims.runTimeSeconds = 31.0083333333333333;
        run.header.claims.shotsFired = 40;
        run.header.claims.hits = 33;
        run.header.claims.score = 4210;
        run.header.claims.objectiveScore = 3000;
        run.header.claims.accuracyBonus = 660;
        run.header.claims.timeBonus = 550;
        run.header.claims.drills.push_back({ "drill01", 9.25, 12, 11, 2, 2, 1400 });
        run.header.claims.drills.push_back({ "drill02", 12.5, 18, 14, 3, 3, 1500 });
        for (std::uint64_t t = 60; t <= frameCount; t += 60)
        {
            run.header.checkpoints.push_back({ t, t * 0x9E3779B97F4A7C15ull });
        }
        run.header.report = { { "schema", 1 }, { "shots", 40 } };
        return run;
    }

    // Recomputes the trailing checksum, as anyone editing a file by hand can.
    std::string Reseal(std::string bytes)
    {
        bytes.resize(bytes.size() - 8);
        StateHasher h;
        h.Bytes(bytes.data(), bytes.size());
        const std::uint64_t v = h.Value();
        for (int i = 0; i < 8; ++i) bytes.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
        return bytes;
    }

    std::size_t FirstFrameOffset(const std::string& bytes)
    {
        std::uint32_t headerBytes = 0;
        for (int i = 0; i < 4; ++i)
        {
            headerBytes |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[6 + i])) << (8 * i);
        }
        return 6 + 4 + headerBytes + 4;
    }

    void TestRoundTrip()
    {
        const RunFile run = SampleRun();
        const std::string bytes = run.Encode();

        RunFile back;
        std::string error;
        CHECK(RunFile::Decode(bytes, back, &error));
        CHECK(error.empty());
        CHECK(back.frames.size() == run.frames.size());
        CHECK(back.frames == run.frames);
        CHECK(back.header.seed == run.header.seed);
        CHECK(back.header.courseHash == run.header.courseHash);
        CHECK(back.header.recorder == "bot");
        CHECK(back.header.actions == run.header.actions);
        CHECK(back.header.claims.Differences(run.header.claims).empty());
        CHECK(back.header.claims.runTimeSeconds == run.header.claims.runTimeSeconds); // bit-exact double
        CHECK(back.header.checkpoints.size() == run.header.checkpoints.size());
        bool sameCheckpoints = back.header.checkpoints.size() == run.header.checkpoints.size();
        for (std::size_t i = 0; sameCheckpoints && i < run.header.checkpoints.size(); ++i)
        {
            sameCheckpoints = back.header.checkpoints[i].tick == run.header.checkpoints[i].tick &&
                              back.header.checkpoints[i].hash == run.header.checkpoints[i].hash;
        }
        CHECK(sameCheckpoints);
        CHECK(back.header.report.value("shots", 0) == 40);

        // Encoding is canonical: decode -> encode reproduces the same bytes.
        CHECK(back.Encode() == bytes);
    }

    void TestCompactEncoding()
    {
        // An idle tick (nothing held, no mouse movement) costs one byte.
        RunFile run = SampleRun(0);
        const std::size_t empty = run.Encode().size();
        run.frames.assign(1200, ActionFrame{});
        CHECK(run.Encode().size() == empty + 1200);

        // Holding a key is stored once, when it changes.
        run.frames.assign(1200, ActionFrame{});
        for (auto& f : run.frames) f.down = 1u << 4;
        run.frames.front().pressed = 1u << 4;
        CHECK(run.Encode().size() == empty + 1200 + 4 + 4);

        // A typical recording is far below a naive 24 bytes per tick.
        const RunFile busy = SampleRun(12000);
        const std::size_t headerAndChecksum = SampleRun(0).Encode().size();
        CHECK(busy.Encode().size() - headerAndChecksum < 12000 * 12);
    }

    void TestCorruptionIsDetected()
    {
        const std::string bytes = SampleRun().Encode();
        RunFile out;
        std::string error;

        std::string flipped = bytes;
        flipped[bytes.size() / 2] = static_cast<char>(flipped[bytes.size() / 2] ^ 0x01);
        CHECK(!RunFile::Decode(flipped, out, &error));
        CHECK(error.find("checksum") != std::string::npos);

        CHECK(!RunFile::Decode(bytes.substr(0, bytes.size() - 1), out, &error));
        CHECK(!RunFile::Decode(bytes.substr(0, 10), out, &error));
        CHECK(!RunFile::Decode(std::string(), out, &error));

        std::string wrongMagic = bytes;
        wrongMagic[0] = 'X';
        CHECK(!RunFile::Decode(Reseal(wrongMagic), out, &error));
        CHECK(error.find("not a GD-Engine run file") != std::string::npos);

        std::string wrongVersion = bytes;
        wrongVersion[5] = 99;
        CHECK(!RunFile::Decode(Reseal(wrongVersion), out, &error));
        CHECK(error.find("version") != std::string::npos);

        // Trailing garbage before the checksum.
        std::string extra = bytes;
        extra.insert(extra.size() - 8, "zz");
        CHECK(!RunFile::Decode(Reseal(extra), out, &error));
    }

    void TestChecksumIsNotTrust()
    {
        // The checksum only catches accidents: a hand-edited, resealed file
        // decodes fine. Re-simulation is what rejects it (see run_reject_*).
        RunFile run = SampleRun(600);
        run.header.claims.score += 5000;
        const std::string forged = Reseal(run.Encode());
        RunFile out;
        std::string error;
        CHECK(RunFile::Decode(forged, out, &error));
        CHECK(out.header.claims.score == SampleRun(600).header.claims.score + 5000);
    }

    void TestMalformedFramesAreRejected()
    {
        RunFile out;
        std::string error;

        // Unknown flag bits.
        std::string bytes = SampleRun(10).Encode();
        bytes[FirstFrameOffset(bytes)] = static_cast<char>(0x80);
        CHECK(!RunFile::Decode(Reseal(bytes), out, &error));
        CHECK(error.find("frame 0") != std::string::npos);

        // Action bits that the action table does not name.
        RunFile run = SampleRun(10);
        run.header.actions = { "Fire", "Jump", "MoveForward" };
        run.frames.assign(10, ActionFrame{});
        run.frames[3].pressed = 1u << 3;
        CHECK(!RunFile::Decode(run.Encode(), out, &error));
        CHECK(error.find("frame 3") != std::string::npos);

        // Non-finite look deltas.
        run.frames.assign(10, ActionFrame{});
        run.frames[5].lookX = std::numeric_limits<float>::quiet_NaN();
        CHECK(!RunFile::Decode(run.Encode(), out, &error));
        run.frames[5].lookX = std::numeric_limits<float>::infinity();
        CHECK(!RunFile::Decode(run.Encode(), out, &error));
        run.frames[5].lookX = 3.5f;
        CHECK(RunFile::Decode(run.Encode(), out, &error));
    }

    void TestHeaderValidation()
    {
        RunFile out;
        std::string error;

        RunFile run = SampleRun(5);
        run.header.tickRate = 0.0;
        CHECK(!RunFile::Decode(run.Encode(), out, &error));

        run = SampleRun(5);
        run.header.actions.clear();
        run.frames.assign(5, ActionFrame{});
        CHECK(!RunFile::Decode(run.Encode(), out, &error));

        run = SampleRun(5);
        run.header.actions.assign(eng::InputManager::kMaxFrameActions + 1, "A");
        CHECK(!RunFile::Decode(run.Encode(), out, &error));

        run = SampleRun(5);
        run.header.actions.assign(eng::InputManager::kMaxFrameActions, "A");
        run.frames.assign(5, ActionFrame{});
        run.frames[0].down = 0x80000000u; // bit 31 is valid with 32 actions
        CHECK(RunFile::Decode(run.Encode(), out, &error));

        // Header JSON missing required keys.
        std::string bytes = SampleRun(1).Encode();
        const std::size_t at = bytes.find("\"courseHash\"");
        CHECK(at != std::string::npos);
        bytes.replace(at, 12, "\"courseHasX\"");
        CHECK(!RunFile::Decode(Reseal(bytes), out, &error));
    }

    void TestSaveAndLoad()
    {
        const auto path = (std::filesystem::temp_directory_path() / "gd_replay_tests.gdrun").string();
        const RunFile run = SampleRun(900);
        std::string error;
        CHECK(run.Save(path, &error));
        CHECK(!std::filesystem::exists(path + ".tmp")); // written atomically, temp removed

        RunFile back;
        CHECK(RunFile::Load(path, back, &error));
        CHECK(back.frames == run.frames);
        std::filesystem::remove(path);

        CHECK(!RunFile::Load(path, back, &error));
        CHECK(!error.empty());
    }

    void TestClaimDifferences()
    {
        const RunClaims claimed = SampleRun(0).header.claims;
        RunClaims simulated = claimed;
        CHECK(claimed.Differences(simulated).empty());

        simulated.score -= 500;
        simulated.hits -= 1;
        const auto diffs = claimed.Differences(simulated);
        CHECK(diffs.size() == 2);
        bool sawScore = false;
        for (const auto& d : diffs) sawScore = sawScore || d == "hits: claimed 33, simulated 32" ||
                                               d == "score: claimed 4210, simulated 3710";
        CHECK(sawScore);

        simulated = claimed;
        simulated.runTimeSeconds = std::nextafter(claimed.runTimeSeconds, 1e9); // one ulp is a difference
        CHECK(claimed.Differences(simulated).size() == 1);

        simulated = claimed;
        simulated.drills.pop_back();
        CHECK(!claimed.Differences(simulated).empty());
        simulated = claimed;
        simulated.drills[1].shotsFired += 1;
        const auto drillDiffs = claimed.Differences(simulated);
        CHECK(drillDiffs.size() == 1 && drillDiffs[0].rfind("drill[1].shotsFired", 0) == 0);

        // JSON round trip of claims.
        CHECK(RunClaims::FromJson(claimed.ToJson()).Differences(claimed).empty());
    }

    void TestStateHasher()
    {
        auto hashF32 = [](float v) { StateHasher h; h.F32(v); return h.Value(); };
        auto hashF64 = [](double v) { StateHasher h; h.F64(v); return h.Value(); };

        CHECK(hashF32(0.0f) == hashF32(-0.0f));
        CHECK(hashF64(0.0) == hashF64(-0.0));
        CHECK(hashF32(std::numeric_limits<float>::quiet_NaN()) == hashF32(-std::numeric_limits<float>::quiet_NaN()));
        CHECK(hashF32(1.0f) != hashF32(std::nextafter(1.0f, 2.0f)));
        CHECK(hashF64(1.0) != hashF64(std::nextafter(1.0, 2.0)));

        StateHasher a, b;
        a.I32(1); a.I32(2);
        b.I32(2); b.I32(1);
        CHECK(a.Value() != b.Value()); // order matters

        StateHasher s1, s2;
        s1.Str("ab"); s1.Str("c");
        s2.Str("a"); s2.Str("bc");
        CHECK(s1.Value() != s2.Value()); // strings are length-prefixed

        // FNV-1a 64 reference value: empty input = offset basis; "a" = af63dc4c8601ec8c.
        StateHasher empty;
        CHECK(empty.Value() == 0xcbf29ce484222325ull);
        StateHasher letter;
        letter.Bytes("a", 1);
        CHECK(letter.Value() == 0xaf63dc4c8601ec8cull);

        const std::string hex = HashToHex(0x00ab00cd00ef0012ull);
        CHECK(hex.size() == 16);
        CHECK(std::stoull(hex, nullptr, 16) == 0x00ab00cd00ef0012ull);
    }

    void TestMakeTestFramesIsDeterministic()
    {
        const auto a = MakeTestFrames(3000, 9u, 5);
        const auto b = MakeTestFrames(3000, 9u, 5);
        const auto c = MakeTestFrames(3000, 10u, 5);
        CHECK(a == b);
        CHECK(a != c);
        bool withinTable = true;
        bool consistentEdges = true;
        std::uint32_t prev = 0;
        for (const auto& f : a)
        {
            withinTable = withinTable && ((f.down | f.pressed | f.released) & ~0x1Fu) == 0;
            consistentEdges = consistentEdges && f.pressed == (f.down & ~prev) && f.released == (prev & ~f.down);
            prev = f.down;
        }
        CHECK(withinTable);
        CHECK(consistentEdges);
    }

    void TestInputFramesCaptureAndInject()
    {
        auto& input = eng::Engine::GetInstance().GetInputManager();
        const std::string map = R"({ "actions": {
            "MoveForward": [ { "device": "keyboard", "code": "W" } ],
            "Fire":        [ { "device": "mouse", "code": "LEFT" } ],
            "WeaponNext":  [ { "device": "mouse", "code": "WHEEL_UP" } ],
            "Jump":        [ { "device": "keyboard", "code": "Space" } ] } })";
        std::string error;
        CHECK(input.LoadActionMap(map, &error));
        const auto table = input.GetActionNames();
        CHECK((table == std::vector<std::string>{ "Fire", "Jump", "MoveForward", "WeaponNext" })); // sorted, stable
        const std::uint32_t fire = 1u << 0, forward = 1u << 2, next = 1u << 3;

        // Capture: live devices -> actions.
        input.ClearStates();
        input.SetKeyPressed(kKeyW, true);
        input.SetMousePositionOld({ 100.0f, 100.0f });
        input.SetMousePositionCurrent({ 110.0f, 95.0f });
        input.SetMousePositionChanged(true);
        input.AddScroll(1.0f);
        ActionFrame live = input.CaptureFrame(table);
        CHECK(live.down == (forward | next));     // a wheel notch reads as held for its tick
        CHECK(live.pressed == (forward | next));
        CHECK(live.released == 0);
        CHECK(live.lookX == 10.0f && live.lookY == -5.0f);
        CHECK(live.scroll == 1.0f);

        // End of tick: edges clear, the mouse baseline moves to the current position.
        input.ClearStates();
        live = input.CaptureFrame(table);
        CHECK(live.down == forward && live.pressed == 0);
        CHECK(live.lookX == 0.0f && live.lookY == 0.0f && live.scroll == 0.0f);
        input.SetMousePositionCurrent({ 113.0f, 95.0f });
        input.SetMousePositionChanged(true);
        CHECK(input.CaptureFrame(table).lookX == 3.0f); // relative to the moved baseline

        // Inject: actions answer from the frame, the real keyboard is ignored.
        ActionFrame f;
        f.down = fire;
        f.pressed = fire;
        f.lookX = -7.0f;
        f.lookY = 2.0f;
        f.scroll = -1.0f;
        input.InjectFrame(table, f);
        CHECK(input.IsInjecting());
        CHECK(input.IsActionDown("Fire"));
        CHECK(input.WasActionPressed("Fire"));
        CHECK(!input.IsActionDown("MoveForward"));   // W is physically held, but not in the frame
        CHECK(!input.IsKeyPressed(kKeyW));          // raw device queries are muted
        CHECK(!input.IsMouseButtonPressed(kMouseLeft));
        CHECK(!input.IsActionDown("NotAnAction"));
        CHECK(input.IsMousePositionChanged());
        const glm::vec2 delta = input.GetMousePositionCurrent() - input.GetMousePositionOld();
        CHECK(delta.x == -7.0f && delta.y == 2.0f);
        CHECK(input.GetScrollDelta() == -1.0f);
        CHECK(input.CaptureFrame(table) == f);

        input.SetSuppressed(true);
        CHECK(!input.IsActionDown("Fire"));
        CHECK(input.GetScrollDelta() == 0.0f);
        input.SetSuppressed(false);

        // Any frame survives inject -> capture unchanged (the replay invariant).
        bool allSame = true;
        for (const auto& frame : MakeTestFrames(2000, 77u, table.size()))
        {
            input.InjectFrame(table, frame);
            allSame = allSame && input.CaptureFrame(table) == frame;
        }
        CHECK(allSame);

        // Still-frame: no movement means no mouse change.
        input.InjectFrame(table, ActionFrame{});
        CHECK(!input.IsMousePositionChanged());

        input.ClearInjectedFrame();
        CHECK(!input.IsInjecting());
        CHECK(input.IsKeyPressed(kKeyW));
        CHECK(input.IsActionDown("MoveForward"));

        input.SetKeyPressed(kKeyW, false);
        input.ClearStates();
        input.ClearActionMap();
    }

    void TestSimulationStopwatch()
    {
        game::Stopwatch sw;
        sw.SetSimulationTime(true);
        CHECK(sw.UsesSimulationTime());
        sw.Advance(1.0);                 // not running: ignored
        CHECK(sw.ElapsedSeconds() == 0.0);

        sw.Start();
        const double tick = 1.0 / 120.0;
        double expected = 0.0;
        for (int i = 0; i < 360; ++i)
        {
            sw.Advance(tick);
            expected += tick;
        }
        CHECK(sw.ElapsedSeconds() == expected); // exactly the sum of the ticks, no wall clock
        CHECK(std::fabs(sw.ElapsedSeconds() - 3.0) < 1e-9);

        sw.Stop();
        sw.Advance(5.0);
        CHECK(sw.ElapsedSeconds() == expected);
        sw.Start();
        sw.Advance(0.5);
        CHECK(sw.ElapsedSeconds() == expected + 0.5);
        sw.Reset();
        CHECK(sw.ElapsedSeconds() == 0.0);
        CHECK(!sw.IsRunning());

        game::Stopwatch wall;           // wall-clock mode ignores Advance
        wall.Start();
        wall.Advance(100.0);
        CHECK(wall.ElapsedSeconds() < 50.0);
    }
}

int main()
{
    TestRoundTrip();
    TestCompactEncoding();
    TestCorruptionIsDetected();
    TestChecksumIsNotTrust();
    TestMalformedFramesAreRejected();
    TestHeaderValidation();
    TestSaveAndLoad();
    TestClaimDifferences();
    TestStateHasher();
    TestMakeTestFramesIsDeterministic();
    TestInputFramesCaptureAndInject();
    TestSimulationStopwatch();

    std::cout << "replay_tests: " << (g_checks - g_failures) << '/' << g_checks << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
