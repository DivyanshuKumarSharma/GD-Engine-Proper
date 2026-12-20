#pragma once
#include <eng.h>
#include <memory>
#include <string>
#include <vector>

#include "project/CourseProject.h"
#include "replay/RunFile.h"

class Player;

namespace game
{
    class CourseDirector;
    class SelfTest;
    class AimTracker;
    namespace replay { class InputBot; }
}

class Game : public eng::Application
{
public:
    // Play:      the normal game. With a project, every run is simulated in
    //            fixed ticks and saved to <project>/runs/ as a verifiable .gdrun.
    // Verify:    headless; re-simulate a .gdrun from scratch and accept or
    //            reject what it claims (exit code 0 = verified, 2 = rejected).
    // Replay:    watch a .gdrun play back in real time.
    // BotRecord: headless; an input-only bot plays and its run is recorded.
    enum class Mode { Play, Verify, Replay, BotRecord };

    Game();
    ~Game() override;

    void SetSelfTest(bool enabled) { m_selfTest = enabled; }
    void SetScreenshotDir(std::string dir) { m_screenshotDir = std::move(dir); }
    // Play a CourseMaker project folder instead of the bundled example.
    void SetProjectRoot(std::string root) { m_projectRoot = std::move(root); }
    void SetMode(Mode mode, std::string runPath) { m_mode = mode; m_runPath = std::move(runPath); }
    // Test hooks for Verify: "claims" inflates the claimed score, "input"
    // nudges the aim in the middle of the run. Both must be rejected.
    void SetTamper(std::string tamper) { m_tamper = std::move(tamper); }
    void SetBotSeconds(double seconds) { m_botSeconds = seconds; }
    int ExitCode() const { return m_exitCode; }

    void RegisterTypes() override;
    bool Init() override;
    void BeforeTick(unsigned long long tick) override;
    void Update(float deltaTime) override;
    void Destroy() override;

private:
    bool BuildWorld(bool freshPhysics);
    void StartFreshRun();
    void AfterTickRunBookkeeping();
    void FinishRecording(bool completed);
    void FinishPlayback();
    bool LoadRunForPlayback();

    std::shared_ptr<eng::Scene> m_scene;
    std::unique_ptr<game::CourseDirector> m_director;
    std::unique_ptr<game::SelfTest> m_selfTestRunner;
    std::unique_ptr<game::AimTracker> m_aim;
    Player* m_player = nullptr;
    bool m_selfTest = false;
    std::string m_screenshotDir;
    std::string m_projectRoot;

    // Course data, kept so every run can rebuild an identical world.
    bool m_hasProject = false;
    game::CourseProject m_project;
    nlohmann::json m_playableScene;
    std::string m_courseHash;
    std::vector<std::string> m_actionTable;

    // Run state.
    Mode m_mode = Mode::Play;
    std::string m_runPath;
    std::string m_tamper;
    double m_botSeconds = 75.0;
    bool m_runRequested = false;
    bool m_runActive = false;
    bool m_runFinishing = false;
    std::uint32_t m_runSeed = 0;
    game::replay::RunFile m_recording;              // Play / BotRecord
    game::replay::RunFile m_playback;               // Verify / Replay
    std::size_t m_frameIndex = 0;
    std::size_t m_checkpointCursor = 0;
    long long m_firstDivergentTick = -1;
    std::unique_ptr<game::replay::InputBot> m_bot;
    int m_exitCode = 0;
};
