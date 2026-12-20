#include "game.h"
#include <eng.h>

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

// GameDevelopmentProject [project-folder] [options]
//   (no options)              play; every run is recorded to <project>/runs/
//   --verify <run.gdrun>      re-simulate a run headless; exit 0 verified, 2 rejected,
//                             3 verified but flagged for review (inhuman aim statistics)
//   --replay <run.gdrun>      watch a recorded run
//   --bot-record <out.gdrun>  headless input-bot run, recorded (tests / demos)
//   --bot-seconds <n>         bot run length cap (default 75)
//   --tamper claims|input     (with --verify) corrupt the run in memory; must be rejected
//   --selftest, --shots <dir> automated playthrough of the bundled course
int main(int argc, char** argv)
{
    bool selfTest = false;
    std::string screenshotDir;
    std::string projectRoot;
    Game::Mode mode = Game::Mode::Play;
    std::string runPath;
    std::string tamper;
    double botSeconds = 75.0;

    for (int i = 1; i < argc; ++i)
    {
        const bool hasValue = i + 1 < argc;
        if (std::strcmp(argv[i], "--selftest") == 0)
        {
            selfTest = true;
        }
        else if (std::strcmp(argv[i], "--shots") == 0 && hasValue)
        {
            screenshotDir = argv[++i];
            selfTest = true; // screenshots are driven by the self-test walking the states
        }
        else if (std::strcmp(argv[i], "--verify") == 0 && hasValue)
        {
            mode = Game::Mode::Verify;
            runPath = argv[++i];
        }
        else if (std::strcmp(argv[i], "--replay") == 0 && hasValue)
        {
            mode = Game::Mode::Replay;
            runPath = argv[++i];
        }
        else if (std::strcmp(argv[i], "--bot-record") == 0 && hasValue)
        {
            mode = Game::Mode::BotRecord;
            runPath = argv[++i];
        }
        else if (std::strcmp(argv[i], "--bot-seconds") == 0 && hasValue)
        {
            botSeconds = std::atof(argv[++i]);
        }
        else if (std::strcmp(argv[i], "--tamper") == 0 && hasValue)
        {
            tamper = argv[++i];
        }
        else if (argv[i][0] != '-')
        {
            projectRoot = argv[i]; // a CourseMaker project folder to play
        }
        else
        {
            std::cerr << "Unknown or incomplete option: " << argv[i] << std::endl;
            return 1;
        }
    }

    Game* game = new Game();
    game->SetSelfTest(selfTest);
    game->SetMode(mode, runPath);
    game->SetTamper(tamper);
    game->SetBotSeconds(botSeconds);
    if (!projectRoot.empty())
    {
        game->SetProjectRoot(projectRoot);
    }
    if (!screenshotDir.empty())
    {
        game->SetScreenshotDir(screenshotDir);
    }

    eng::Engine& engine = eng::Engine::GetInstance();
    engine.SetApplication(game);
    engine.SetHeadless(mode == Game::Mode::Verify || mode == Game::Mode::BotRecord);

    if (engine.Init(1280, 720))
    {
        engine.Run();
    }
    const int exitCode = game->ExitCode(); // the engine owns (and frees) the game

    engine.Destroy();
    return exitCode;
}
