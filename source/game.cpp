#include "game.h"

#include "Bullet.h"
#include "JumpPlatform.h"
#include "Player.h"

#include "analysis/AimTracker.h"
#include "analysis/Plausibility.h"
#include "course/CourseDirector.h"
#include "project/CourseProject.h"
#include "project/PlaySetup.h"
#include "hud/CrosshairComponent.h"
#include "hud/HudPanelComponent.h"
#include "replay/RunRuntime.h"
#include "selftest/SelfTest.h"
#include "targets/KnockTargetComponent.h"
#include "targets/MovingTargetComponent.h"
#include "targets/ReachZoneComponent.h"
#include "targets/TargetComponent.h"

#include <chrono>
#include <ctime>
#include <exception>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    using game::replay::ActionFrame;

    std::string UtcStamp(const char* format)
    {
        const std::time_t now = std::time(nullptr);
        std::tm utc{};
#if defined(_WIN32)
        gmtime_s(&utc, &now);
#else
        gmtime_r(&now, &utc);
#endif
        std::ostringstream s;
        s << std::put_time(&utc, format);
        return s.str();
    }
}

Game::Game() = default;
Game::~Game() = default;

void Game::RegisterTypes()
{
    Player::Register();
    Bullet::Register();
    JumpPlatform::Register();

    game::TargetComponent::Register();
    game::MovingTargetComponent::Register();
    game::KnockTargetComponent::Register();
    game::ReachZoneComponent::Register();
    game::CrosshairComponent::Register();
    game::HudPanelComponent::Register();
}

bool Game::Init()
{
    auto& engine = eng::Engine::GetInstance();
    auto& input = engine.GetInputManager();
    auto& fs = engine.GetFileSystem();

    // A course project (project.json in the asset root, or a folder passed on
    // the command line) drives everything the editor authors: drill list and
    // order, music, audio mix, key bindings, weapon loadout, movement feel.
    // Without one, fall back to the legacy drills/course.json course.
    if (!m_projectRoot.empty())
    {
        fs.SetAssetsRootOverride(m_projectRoot);
    }
    const auto projectRoot = fs.GetAssetsFolder();
    if (std::filesystem::exists(projectRoot / "project.json"))
    {
        const auto loaded = game::CourseProject::Load(projectRoot, m_project);
        m_hasProject = loaded.ok && !m_project.drills.empty();
        if (!loaded.ok)
        {
            std::cerr << "Course project could not be opened (" << loaded.error
                      << ") - falling back to the built-in course." << std::endl;
        }
    }
    if (m_mode != Mode::Play && !m_hasProject)
    {
        std::cerr << "Recording, replaying and verifying runs need a course project (project.json)."
                  << std::endl;
        m_exitCode = 1;
        return false;
    }

    const std::string inputMap = fs.LoadAssetFileText("config/input.json");
    std::string inputError;
    bool inputOk = false;
    try
    {
        if (!inputMap.empty())
        {
            nlohmann::json map = nlohmann::json::parse(inputMap);
            if (m_hasProject)
            {
                std::vector<std::string> unsupported;
                map = game::PlaySetup::MergeInputMap(map, m_project.bindings, &unsupported);
                for (const auto& u : unsupported)
                {
                    std::cerr << "Ignoring unrecognised key binding " << u << std::endl;
                }
            }
            inputOk = input.LoadActionMap(map.dump(), &inputError);
        }
    }
    catch (const std::exception& exception)
    {
        inputError = exception.what();
    }
    if (!inputOk)
    {
        std::cerr << "Failed to load input configuration: "
                  << (inputError.empty() ? "asset is empty or missing" : inputError)
                  << std::endl;
        m_exitCode = 1;
        return false;
    }

    if (m_hasProject)
    {
        auto& audio = engine.GetAudioManager();
        audio.SetMasterVolume(m_mode == Mode::Verify || m_mode == Mode::BotRecord ? 0.0f : m_project.masterVolume);
        audio.SetMusicVolume(m_project.musicVolume);
        audio.SetEffectsVolume(m_project.effectsVolume);

        // Same setup the editor's playtest applies (PlaySetup): authored
        // movement feel + the project's weapons. The bundled example has a
        // menu scene; a project made in CourseMaker plays its environment
        // directly (no menu - the run starts at once).
        const std::string scenePath = std::filesystem::exists(projectRoot / "scenes" / "scene.sc")
            ? std::string("scenes/scene.sc") : m_project.environmentScene;
        try
        {
            m_playableScene = nlohmann::json::parse(fs.LoadAssetFileText(scenePath));
            game::PlaySetup::StripDrillRoot(m_playableScene);
            game::PlaySetup::ApplyMovement(m_playableScene, m_project.movementDefaults);
            game::PlaySetup::ApplyLoadout(m_playableScene, game::PlaySetup::ResolveLoadout(m_project, nullptr));
        }
        catch (const std::exception& exception)
        {
            std::cerr << "Failed to parse the main scene: " << exception.what() << std::endl;
            m_exitCode = 1;
            return false;
        }

        m_courseHash = game::replay::CourseFingerprint(
            m_playableScene, m_project, fs.LoadAssetFileText("config/player.json"));
        m_actionTable = input.GetActionNames();
        if (m_actionTable.size() > eng::InputManager::kMaxFrameActions)
        {
            std::cerr << "More than " << eng::InputManager::kMaxFrameActions
                      << " input actions - runs cannot be recorded." << std::endl;
            if (m_mode != Mode::Play)
            {
                m_exitCode = 1;
                return false;
            }
        }

        // Deterministic simulation: fixed ticks for physics and gameplay.
        // (The self-test harness keeps the classic loop it was written for.)
        if (!m_selfTest)
        {
            engine.SetFixedTimestep(game::replay::kTickRate);
        }
        if (m_mode == Mode::Verify || m_mode == Mode::BotRecord)
        {
            engine.SetTicksPerFrameOverride(480); // as fast as the CPU allows
        }
        if (m_mode == Mode::Verify || m_mode == Mode::Replay)
        {
            if (!LoadRunForPlayback())
            {
                return false;
            }
        }
    }

    if (!BuildWorld(false))
    {
        m_exitCode = 1;
        return false;
    }

#ifndef NDEBUG
    try
    {
        const std::string serializedScene = m_scene->Serialize().dump();
        const auto roundTripDocument = nlohmann::json::parse(serializedScene);
        if (!roundTripDocument.contains("objects") || !roundTripDocument["objects"].is_array())
        {
            std::cerr << "Scene serialization validation failed." << std::endl;
            return false;
        }
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Scene serialization validation failed: " << exception.what() << std::endl;
        return false;
    }
#endif

    if (m_hasProject)
    {
        std::cout << "Playing course '" << m_project.name << "' (" << m_project.drills.size()
                  << " drills) from " << projectRoot.string() << std::endl;
        const bool noMenu = engine.GetUIInputSystem().GetCanvas() == nullptr;
        if (m_mode != Mode::Play || (noMenu && !m_selfTest))
        {
            m_runRequested = true; // starts at the first tick, from a fresh world
        }
    }

    if (m_selfTest)
    {
        m_selfTestRunner = std::make_unique<game::SelfTest>(m_scene.get(), m_director.get(), m_player);
        if (!m_screenshotDir.empty())
        {
            m_selfTestRunner->SetScreenshotDir(m_screenshotDir);
        }
    }

    engine.GetGraphicsAPI().SetClearColor(
        117.0f / 256.0f, 187.0f / 256.0f, 253.0f / 256.0f, 1.0f);
    return true;
}

bool Game::BuildWorld(bool freshPhysics)
{
    auto& engine = eng::Engine::GetInstance();

    // Tear down in dependency order: the director (HUD, runner) refers to
    // scene objects; the UI system holds a raw pointer to the menu canvas.
    m_aim.reset();
    m_director.reset();
    m_player = nullptr;
    engine.GetUIInputSystem().SetCanvas(nullptr);
    engine.SetScene(nullptr);
    m_scene.reset();

    if (freshPhysics)
    {
        // Same empty Bullet world for every run - broadphase ids, pair order
        // and solver state otherwise depend on everything that came before.
        auto& physics = engine.GetPhysicsManager();
        if (!physics.ResetWorld())
        {
            std::cerr << "Physics world still holds " << physics.GetObjectCount()
                      << " objects after teardown; this run may not verify." << std::endl;
        }
    }

    std::shared_ptr<eng::Scene> scene;
    if (m_hasProject)
    {
        scene = eng::Scene::CreateFromDocument(m_playableScene);
    }
    else
    {
        scene = eng::Scene::Load("scenes/scene.sc");
    }
    if (!scene)
    {
        std::cerr << "Failed to load the main scene." << std::endl;
        return false;
    }
    m_scene = scene;
    engine.SetScene(m_scene);

    eng::GameObject* playerObject = m_scene->FindObjectByName("MainPlayer");
    if (!playerObject || std::string(playerObject->GetTypeName()) != "Player")
    {
        std::cerr << "Scene is missing a 'MainPlayer' Player object." << std::endl;
        return false;
    }
    m_player = static_cast<Player*>(playerObject);

    eng::CanvasComponent* menuCanvas = engine.GetUIInputSystem().GetCanvas();
    if (!menuCanvas && !m_hasProject)
    {
        std::cerr << "Scene has no active canvas." << std::endl;
        return false;
    }

    m_director = std::make_unique<game::CourseDirector>();
    m_director->onQuitRequested = [this]() { SetNeedsToBeClosed(true); };
    if (m_selfTest && m_screenshotDir.empty())
    {
        m_director->SetFastTransitions(true);
    }
    if (m_hasProject)
    {
        std::vector<game::DrillDefinition> drills;
        for (const auto& drill : m_project.drills)
        {
            drills.push_back(drill.ToRuntime());
        }
        m_director->Init(m_scene.get(), m_player, menuCanvas, std::move(drills));
        if (!m_selfTest)
        {
            m_director->onRunRequested = [this]() { m_runRequested = true; };
        }
        m_director->SetPersistRecords(m_mode == Mode::Play);
    }
    else
    {
        m_director->Init(m_scene.get(), m_player, menuCanvas);
    }
    m_director->onRunCompleted = [this]()
    {
        if (m_runActive) { m_runFinishing = true; } // wrapped up after this tick
    };
    m_aim = std::make_unique<game::AimTracker>(m_scene.get(), m_director.get());
    return true;
}

bool Game::LoadRunForPlayback()
{
    std::string error;
    if (!game::replay::RunFile::Load(m_runPath, m_playback, &error))
    {
        std::cerr << "RUN REJECTED: " << error << std::endl;
        m_exitCode = 2;
        return false;
    }
    const auto& h = m_playback.header;
    std::vector<std::string> problems;
    if (h.simulationVersion != game::replay::kSimulationVersion)
    {
        problems.push_back("recorded with simulation version " + std::to_string(h.simulationVersion) +
                           ", this build runs " + std::to_string(game::replay::kSimulationVersion));
    }
    if (h.tickRate != game::replay::kTickRate)
    {
        problems.push_back("tick rate " + std::to_string(h.tickRate) + " is not supported");
    }
    if (h.courseHash != m_courseHash)
    {
        problems.push_back("recorded on a different version of this course (course " + h.courseHash +
                           ", installed " + m_courseHash + ")");
    }
    if (h.actions != m_actionTable)
    {
        problems.push_back("the run's input action table does not match this course's");
    }
    if (h.claims.endTick != m_playback.frames.size())
    {
        problems.push_back("claims " + std::to_string(h.claims.endTick) + " ticks but stores " +
                           std::to_string(m_playback.frames.size()) + " input frames");
    }
    if (!problems.empty())
    {
        for (const auto& p : problems) std::cerr << "  - " << p << std::endl;
        std::cerr << "RUN REJECTED before simulation" << std::endl;
        m_exitCode = 2;
        return false;
    }

    if (m_tamper == "claims")
    {
        m_playback.header.claims.score += 500;
        m_playback.header.claims.hits += 1;
        std::cout << "[tamper] inflated the claimed score by 500 and hits by 1" << std::endl;
    }
    else if (m_tamper == "input" && m_playback.frames.size() > 120)
    {
        const std::size_t mid = m_playback.frames.size() / 2;
        for (std::size_t i = mid; i < mid + 30 && i < m_playback.frames.size(); ++i)
        {
            m_playback.frames[i].lookX += 6.0f;
        }
        std::cout << "[tamper] nudged the aim by 6 px for 30 ticks from tick " << mid << std::endl;
    }

    m_runSeed = h.seed;
    std::cout << (m_mode == Mode::Verify ? "Verifying" : "Replaying") << " run: "
              << m_playback.frames.size() << " ticks (" << std::fixed << std::setprecision(2)
              << m_playback.frames.size() / h.tickRate << " s), recorded "
              << h.recordedAtUtc << " by " << h.recorder << std::endl;
    return true;
}

void Game::StartFreshRun()
{
    auto& engine = eng::Engine::GetInstance();
    if (!BuildWorld(true))
    {
        m_exitCode = 1;
        SetNeedsToBeClosed(true);
        return;
    }

    if (m_mode == Mode::Play || m_mode == Mode::BotRecord)
    {
        m_runSeed = m_mode == Mode::BotRecord ? 20261204u
            : static_cast<std::uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        m_recording = game::replay::RunFile{};
        auto& h = m_recording.header;
        h.seed = m_runSeed;
        h.courseName = m_project.name;
        h.courseHash = m_courseHash;
        h.recordedAtUtc = UtcStamp("%Y-%m-%dT%H:%M:%SZ");
        h.recorder = m_mode == Mode::BotRecord ? "bot" : "player";
        h.actions = m_actionTable;
        if (m_mode == Mode::BotRecord)
        {
            m_bot = std::make_unique<game::replay::InputBot>(m_runSeed);
        }
    }
    m_frameIndex = 0;
    m_checkpointCursor = 0;
    m_firstDivergentTick = -1;
    m_runFinishing = false;

    m_player->SeedSpread(m_runSeed);
    m_director->StartRun();
    m_runActive = m_actionTable.size() <= eng::InputManager::kMaxFrameActions;
    (void)engine;
}

void Game::BeforeTick(unsigned long long /*tick*/)
{
    if (m_runRequested)
    {
        m_runRequested = false;
        StartFreshRun();
    }
    if (!m_runActive)
    {
        return;
    }

    auto& input = eng::Engine::GetInstance().GetInputManager();
    ActionFrame frame;
    switch (m_mode)
    {
    case Mode::Play:
        // The live devices, reduced to exactly what the simulation reads -
        // and then injected, so the run provably consumes the recorded frame.
        frame = input.CaptureFrame(m_actionTable);
        m_recording.frames.push_back(frame);
        break;
    case Mode::BotRecord:
        frame = m_bot->Next(m_actionTable, *m_director, *m_player, *m_scene);
        m_recording.frames.push_back(frame);
        break;
    case Mode::Verify:
    case Mode::Replay:
        if (m_frameIndex < m_playback.frames.size())
        {
            frame = m_playback.frames[m_frameIndex];
        }
        break;
    }
    input.InjectFrame(m_actionTable, frame);
    ++m_frameIndex;
}

void Game::Update(float deltaTime)
{
    if (!m_selfTest)
    {
        // During a run these read this tick's injected frame, so pausing and
        // resuming are part of the recording like every other input.
        auto& input = eng::Engine::GetInstance().GetInputManager();
        if (input.WasActionPressed("Pause"))
        {
            m_director->OnPausePressed();
        }
        if (input.WasActionPressed("Confirm"))
        {
            m_director->OnConfirmPressed();
        }
    }

    // The director runs before the scene so anything it spawns, destroys or
    // resets happens while the scene is not mid-iteration.
    m_director->Update(deltaTime);
    if (m_aim)
    {
        m_aim->Update();
    }

    m_scene->Update(deltaTime);

    if (m_runActive)
    {
        AfterTickRunBookkeeping();
    }

    if (m_selfTestRunner && m_selfTestRunner->Update(deltaTime))
    {
        std::cout << (m_selfTestRunner->Passed() ? "SELF-TEST PASSED" : "SELF-TEST FAILED")
                  << "  (" << m_selfTestRunner->Failures() << " failures / "
                  << m_selfTestRunner->Checks() << " checks)" << std::endl;
        SetNeedsToBeClosed(true);
    }
}

void Game::AfterTickRunBookkeeping()
{
    const std::uint64_t ticks = m_frameIndex; // frames consumed so far
    if (ticks % game::replay::kCheckpointInterval == 0)
    {
        const std::uint64_t hash = game::replay::HashSimulationState(ticks, *m_director, *m_player, *m_scene);
        if (m_mode == Mode::Play || m_mode == Mode::BotRecord)
        {
            m_recording.header.checkpoints.push_back({ ticks, hash });
        }
        else
        {
            const auto& expected = m_playback.header.checkpoints;
            while (m_checkpointCursor < expected.size() && expected[m_checkpointCursor].tick < ticks)
            {
                ++m_checkpointCursor;
            }
            if (m_checkpointCursor < expected.size() && expected[m_checkpointCursor].tick == ticks &&
                expected[m_checkpointCursor].hash != hash && m_firstDivergentTick < 0)
            {
                m_firstDivergentTick = static_cast<long long>(ticks);
            }
        }
    }

    switch (m_mode)
    {
    case Mode::Play:
        if (m_runFinishing)
        {
            FinishRecording(true);
        }
        else if (m_director->State() == game::GameState::MainMenu)
        {
            // Left the run before finishing it: nothing to keep.
            m_runActive = false;
            eng::Engine::GetInstance().GetInputManager().ClearInjectedFrame();
        }
        break;
    case Mode::BotRecord:
        if (m_runFinishing || ticks >= static_cast<std::uint64_t>(m_botSeconds * game::replay::kTickRate))
        {
            FinishRecording(m_runFinishing);
        }
        break;
    case Mode::Verify:
    case Mode::Replay:
        if (ticks >= m_playback.frames.size())
        {
            FinishPlayback();
        }
        break;
    }
}

void Game::FinishRecording(bool completed)
{
    m_runActive = false;
    m_runFinishing = false;
    eng::Engine::GetInstance().GetInputManager().ClearInjectedFrame();

    const std::uint64_t ticks = m_frameIndex;
    auto& h = m_recording.header;
    h.claims = game::replay::ClaimsFromDirector(*m_director, ticks);
    // Close with a checkpoint on the final tick so the end state is pinned too.
    if (h.checkpoints.empty() || h.checkpoints.back().tick != ticks)
    {
        h.checkpoints.push_back({ ticks, game::replay::HashSimulationState(ticks, *m_director, *m_player, *m_scene) });
    }
    if (m_aim)
    {
        h.report = m_aim->Report();
    }

    std::string path = m_runPath;
    if (path.empty())
    {
        const auto runs = eng::Engine::GetInstance().GetFileSystem().GetAssetsFolder() / "runs";
        std::error_code ec;
        std::filesystem::create_directories(runs, ec);
        path = (runs / (UtcStamp("%Y%m%d-%H%M%S") + "_" + std::to_string(h.claims.score) + ".gdrun")).string();
    }
    std::string error;
    if (m_recording.Save(path, &error))
    {
        std::cout << "Run recorded: " << path << "  (" << (completed ? "completed" : "incomplete")
                  << ", " << ticks << " ticks, score " << h.claims.score << ", "
                  << h.claims.hits << "/" << h.claims.shotsFired << " hits)" << std::endl;
        if (m_aim)
        {
            std::cout << "Aim report: " << m_aim->Summary() << std::endl;
        }
    }
    else
    {
        std::cerr << "Could not save the run: " << error << std::endl;
        m_exitCode = 1;
    }

    if (m_mode == Mode::BotRecord)
    {
        SetNeedsToBeClosed(true);
    }
}

void Game::FinishPlayback()
{
    m_runActive = false;
    eng::Engine::GetInstance().GetInputManager().ClearInjectedFrame();

    const auto& claimed = m_playback.header.claims;
    const auto simulated = game::replay::ClaimsFromDirector(*m_director, m_frameIndex);
    const auto differences = claimed.Differences(simulated);

    std::cout << "Simulated " << m_frameIndex << " ticks: " << simulated.finalState
              << ", score " << simulated.score << ", hits " << simulated.hits << "/" << simulated.shotsFired
              << ", time " << std::fixed << std::setprecision(3) << simulated.runTimeSeconds << " s" << std::endl;
    if (m_aim)
    {
        std::cout << "Aim report (recomputed): " << m_aim->Summary() << std::endl;
    }

    const bool verified = differences.empty() && m_firstDivergentTick < 0;
    if (verified)
    {
        std::cout << "RUN VERIFIED - every claim and all " << m_playback.header.checkpoints.size()
                  << " checkpoints reproduced by re-simulation" << std::endl;
        m_exitCode = 0;
        // The score follows from these inputs; whether a person produced them
        // is a separate question, answered (conservatively) from the aim stats.
        const auto flags = m_aim ? game::analysis::PlausibilityFlags(m_aim->Report())
                                 : std::vector<std::string>{};
        if (!flags.empty())
        {
            std::cout << "REVIEW: " << flags.size() << " plausibility flag(s) - inputs look automated:" << std::endl;
            for (const auto& f : flags)
            {
                std::cout << "  - " << f << std::endl;
            }
            m_exitCode = 3;
        }
    }
    else
    {
        if (m_firstDivergentTick >= 0)
        {
            std::cout << "  - simulation diverged from the recording at checkpoint tick "
                      << m_firstDivergentTick << " (" << std::setprecision(2)
                      << m_firstDivergentTick / game::replay::kTickRate << " s)" << std::endl;
        }
        for (const auto& d : differences)
        {
            std::cout << "  - " << d << std::endl;
        }
        std::cout << "RUN REJECTED" << std::endl;
        m_exitCode = 2;
    }

    if (m_mode == Mode::Verify)
    {
        SetNeedsToBeClosed(true);
    }
}

void Game::Destroy()
{
    m_selfTestRunner.reset();
    m_aim.reset();
    m_director.reset();
}
