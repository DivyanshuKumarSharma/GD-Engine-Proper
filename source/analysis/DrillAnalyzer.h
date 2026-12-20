#pragma once

#include "project/CourseProject.h"
#include "targets/PathMotion.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// "Auto-par": estimate how long a drill takes a person, before anyone plays it.
//
// A drill is turned into a model (target sizes, positions, motion paths,
// health, what the objectives require), then a simulated shooter plays it a
// few thousand times. The shooter is a classic human-performance model, not
// a bot: reaction time to GO, a visual-search cost for targets outside the
// central view, Fitts' law for every flick (time grows with
// log2(distance / target size + 1)), a Gaussian aim error that widens with
// weapon spread and target motion, re-click limits, magazines and reloads.
// The result is a time distribution, a 1-10 difficulty, a recommended par
// time and the targets that cost the most - feedback for the course author.
namespace game::analysis
{
    struct AimProfile
    {
        std::string name = "Regular";
        double reactionMean = 0.28;      // s, GO -> first deliberate movement
        double reactionSd = 0.05;
        double fittsA = 0.12;            // s     MT = a + b * log2(D/W + 1)
        double fittsB = 0.13;            // s/bit
        double timeNoise = 0.18;         // log-normal sigma on each movement time
        double aimSdDegrees = 0.30;      // residual aim error at the shot, per axis
        double trackingLagSeconds = 0.08; // moving targets drift this long before the shot lands
        double minShotInterval = 0.11;   // s, fastest deliberate re-click (semi weapons)
        double searchSeconds = 0.20;     // s, finding a target outside the central view
        double centralViewDegrees = 40.0; // targets further off-aim than this need a search

        // "Casual", "Regular", "Expert". Unknown names give Regular.
        static AimProfile Preset(const std::string& name);
    };

    struct TargetModel
    {
        std::string name;
        std::string kind = "Generic";   // normalised TargetKind name, or "Knock"
        std::string tag;                // objective filter tag from the component
        glm::vec3 position = glm::vec3(0.0f);
        float width = 1.0f;             // smallest visible extent, metres
        float health = 0.0f;            // 0 = any hit
        bool knock = false;
        bool moving = false;
        PathMotion path;                // offsets from position when moving
    };

    struct ObjectiveNeed
    {
        std::string type;               // shoot | knock | reach
        std::string kind;               // shoot filter, normalised ("Generic" = any)
        std::string tag;                // "" = any; reach: the zone tag
        int amount = 1;
    };

    struct ZoneModel
    {
        std::string name;
        std::string tag;
        glm::vec3 position = glm::vec3(0.0f);
    };

    struct DrillModel
    {
        std::string drillName;
        glm::vec3 eye = glm::vec3(0.0f, 2.0f, 8.0f);
        std::vector<TargetModel> targets;
        std::vector<ZoneModel> zones;
        std::vector<ObjectiveNeed> needs;
        std::vector<std::string> notes;  // modelling caveats found while reading the drill
    };

    struct TargetReport
    {
        std::string name;
        double angularWidthDegrees = 0.0;
        double angularSpeedDegreesPerSecond = 0.0;
        double hitProbability = 0.0;    // per shot, at the start of the drill
        double meanShots = 0.0;          // when engaged
        double meanSeconds = 0.0;        // engagement time when engaged
        double engagedShare = 0.0;       // fraction of runs that needed it
    };

    struct DrillAnalysis
    {
        int runs = 0;
        int completedRuns = 0;          // runs that could satisfy every objective
        double p10 = 0.0, p25 = 0.0, p50 = 0.0, p75 = 0.0, p90 = 0.0, mean = 0.0;
        double expectedAccuracy = 0.0;
        int engagementsRequired = 0;
        double difficulty = 1.0;        // 1 (trivial) .. 10 (expert-only)
        std::string rating;
        double recommendedPar = 0.0;    // p50 rounded up to 0.5 s
        std::vector<int> histogram;     // 24 bins over [histogramMin, histogramMax]
        double histogramMin = 0.0, histogramMax = 0.0;
        std::vector<TargetReport> targets; // sorted, most expensive first
        std::vector<std::string> notes;
    };

    // `courseObjects` is the course (environment) scene's object list: its
    // targets are live during every drill, so objectives without a tag filter
    // can count them. A "DrillRoot" entry in it (the editor's drill layer) is
    // skipped - the drill's own content comes from `drill`.
    DrillModel BuildDrillModel(const DrillDoc& drill, const nlohmann::json& courseObjects = nlohmann::json());

    DrillAnalysis AnalyzeDrill(const DrillModel& model, const WeaponDef& weapon,
                               const MovementSettings& movement, const AimProfile& profile,
                               int runs = 2000, std::uint32_t seed = 1);

    // 1..10 from seconds per required engagement (0.45 s -> 1, 4 s -> 10).
    double DifficultyFromPace(double secondsPerEngagement);
    std::string RatingFor(double difficulty);

    // Least-squares fit of MT = a + b * ID from (ID bits, seconds) samples, so a
    // profile can be calibrated from a player's own measured flicks.
    struct FittsFit
    {
        double a = 0.0;
        double b = 0.0;
        double r2 = 0.0;
        int samples = 0;
        bool ok = false;
    };
    FittsFit FitFitts(const std::vector<std::pair<double, double>>& samples);
}
