#pragma once

#include "course/DrillResult.h"
#include "course/GameState.h"
#include "course/MusicPlayer.h"
#include "drills/DrillDefinition.h"
#include "stats/HighScoreStore.h"
#include "stats/PlayerStats.h"
#include "stats/ScoreCalculator.h"
#include "util/Stopwatch.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <vector>

class Player;

namespace eng
{
    class Scene;
    class GameObject;
    class CanvasComponent;
}

namespace game
{
    class DrillRunner;
    class ShootingController;
    class HudView;

    // Owns the whole course lifecycle: the state machine, the run/drill timers,
    // accuracy stats, scoring and persistence. Driven by Game::Update BEFORE the
    // scene updates, so anything it spawns or resets happens while the scene is
    // not mid-iteration. Holds no rendering code - the HudView observes it through
    // the const accessors below; it never drives the director.
    class CourseDirector
    {
    public:
        CourseDirector();
        ~CourseDirector();

        void Init(eng::Scene* scene, Player* player, eng::CanvasComponent* menuCanvas);
        // Same as above, but the drill list is supplied directly instead of being
        // read from DrillCatalog::Load() - used by tools (the editor's playtest)
        // that already have an authored/edited drill list in memory.
        void Init(eng::Scene* scene, Player* player, eng::CanvasComponent* menuCanvas,
                 std::vector<DrillDefinition> drills);
        void Update(float deltaTime);

        // Shrink the intro / countdown / drill-complete dwells (used by the
        // headless self-test so a full course runs in seconds).
        void SetFastTransitions(bool fast);

        // Per-drill music: starts at GO (the actual drill start), pauses and
        // resumes with the game, stops on drill complete / restart / menu /
        // director teardown. Track volume (the music bus applies on top).
        void SetMusicVolume(float volume) { m_music.SetVolume(volume); }
        const MusicPlayer& Music() const { return m_music; }

        // Input hooks routed from Game.
        void OnPausePressed();
        void OnConfirmPressed();   // "continue" / "retry" depending on state

        // Course control (Play button, results screen, and the self-test harness).
        void StartRun();
        void RetryRun();
        void ReturnToMenu();
        // Jump straight to one drill's intro, skipping the main menu and every
        // other drill - "playtest just this drill" (tools; the editor uses this).
        void BeginDrill(std::size_t index);

        // Test/automation hook: instantly satisfy the active drill's objectives.
        void DebugCompleteActiveDrill();

        // ---- Observation only (HudView + tests); never mutates state ----
        GameState State() const { return m_state; }
        const Player* ActivePlayer() const { return m_player; }
        const DrillDefinition* CurrentDrillDefinition() const { return CurrentDrill(); }
        std::size_t CurrentDrillIndex() const { return m_currentDrill; }
        std::size_t DrillCount() const { return m_drills.size(); }
        const DrillRunner& Runner() const;
        // For observers that subscribe to every resolved round (aim analysis).
        ShootingController* Shooting() { return m_shooting.get(); }
        const PlayerStats& Stats() const { return m_stats; }
        double RunTimeSeconds() const;
        double DrillTimeSeconds() const;
        int CountdownNumber() const;   // 3..1, 0 == "GO", -1 == not counting
        const std::vector<DrillResult>& DrillResults() const { return m_drillResults; }
        const DrillResult* LastDrillResult() const;
        const ScoreBreakdown& FinalScore() const { return m_finalScore; }
        HighScoreStore::SubmitResult FinalRecords() const { return m_finalRecords; }
        const HighScores& Records() const { return m_highScores.Get(); }

        std::function<void()> onQuitRequested;

        // When set, "start a run" requests (the menu's Play button, Confirm on
        // the results screen) go to the host instead of starting in place. The
        // standalone player uses it to rebuild a fresh world first, so every
        // run starts from an identical state and can be recorded and verified.
        std::function<void()> onRunRequested;
        // Fired once when a run reaches the results screen (after scoring).
        std::function<void()> onRunCompleted;

        // Verification re-simulates someone's run: it must not write their
        // score into this machine's high-score table. Default: true.
        void SetPersistRecords(bool persist) { m_persistRecords = persist; }

    private:
        void EnterState(GameState next);
        void UpdateState(float deltaTime);

        void CompleteDrill();
        void CompleteRun();
        void ResetRunState();
        void RefreshHud();

        void SetWorldFrozen(bool frozen);
        const DrillDefinition* CurrentDrill() const;

        eng::Scene* m_scene = nullptr;
        Player* m_player = nullptr;
        eng::CanvasComponent* m_menuCanvas = nullptr;

        GameState m_state = GameState::MainMenu;
        std::vector<DrillDefinition> m_drills;
        std::size_t m_currentDrill = 0;

        std::unique_ptr<DrillRunner> m_runner;
        std::unique_ptr<ShootingController> m_shooting;
        std::unique_ptr<HudView> m_hud;

        PlayerStats m_stats;
        PlayerStats m_statsAtDrillStart;
        Stopwatch m_runTimer;
        Stopwatch m_drillTimer;
        HighScoreStore m_highScores;
        MusicPlayer m_music;

        std::vector<DrillResult> m_drillResults;
        ScoreBreakdown m_finalScore;
        HighScoreStore::SubmitResult m_finalRecords;

        float m_introSeconds = 1.8f;
        float m_countdownSeconds = 3.0f;
        float m_drillCompleteSeconds = 3.2f;

        float m_stateTimer = 0.0f;        // intro / drill-complete dwell
        float m_countdownRemaining = 0.0f;
        int m_countdownShown = 0;
        bool m_drillCompletePending = false;
        bool m_persistRecords = true;
    };
}
