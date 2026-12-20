// Aim model and drill difficulty analyzer (no window / OpenGL).

#include "analysis/AimMath.h"
#include "analysis/DrillAnalyzer.h"
#include "analysis/Plausibility.h"
#include "project/CourseProject.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <sstream>
#include <string>

#ifndef GD_SOURCE_DIR
#define GD_SOURCE_DIR "."
#endif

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

    bool Near(double a, double b, double eps) { return std::fabs(a - b) <= eps; }

    using namespace game;
    using namespace game::analysis;

    nlohmann::json Box(const std::string& name, glm::vec3 p, float w, float h, nlohmann::json extra = nlohmann::json::array())
    {
        nlohmann::json components = nlohmann::json::array();
        components.push_back({ { "type", "MeshComponent" }, { "mesh", { { "type", "box" }, { "x", w }, { "y", h }, { "z", 0.3 } } } });
        for (auto& c : extra) components.push_back(c);
        return { { "name", name }, { "position", { { "x", p.x }, { "y", p.y }, { "z", p.z } } }, { "components", components } };
    }

    nlohmann::json Target(const std::string& kind = "generic", const std::string& tag = "", float health = 0.0f)
    {
        return { { "type", "TargetComponent" }, { "kind", kind }, { "tag", tag }, { "health", health } };
    }

    // One target straight ahead of the start position.
    DrillModel SingleTargetModel(float width, float distance, float pathSpeed = 0.0f, float health = 0.0f)
    {
        DrillModel m;
        m.eye = glm::vec3(0.0f, 2.0f, 0.0f);
        TargetModel t;
        t.name = "T";
        t.kind = "Generic";
        t.width = width;
        t.health = health;
        t.position = glm::vec3(0.0f, 2.0f, -distance);
        if (pathSpeed > 0.0f)
        {
            t.moving = true;
            t.path.Configure({ glm::vec3(-3, 0, 0), glm::vec3(3, 0, 0) }, PathPlayback::PingPong, pathSpeed, false, 0.0f);
        }
        m.targets.push_back(t);
        m.needs.push_back({ "shoot", "Generic", "", 1 });
        return m;
    }

    // A small spread of static targets; `scale` multiplies sizes, `distance` sets range.
    DrillModel GalleryModel(float width, float distance, int count = 6)
    {
        DrillModel m;
        m.eye = glm::vec3(0.0f, 2.0f, 0.0f);
        for (int i = 0; i < count; ++i)
        {
            TargetModel t;
            t.name = "G" + std::to_string(i);
            t.kind = "Generic";
            t.width = width;
            const float angle = glm::radians(-40.0f + 80.0f * static_cast<float>(i) / std::max(1, count - 1));
            t.position = glm::vec3(std::sin(angle) * distance, 2.0f + 0.5f * static_cast<float>(i % 2), -std::cos(angle) * distance);
            m.targets.push_back(t);
        }
        m.needs.push_back({ "shoot", "Generic", "", count });
        return m;
    }

    const WeaponDef& Pistol()
    {
        static const WeaponDef pistol = [] {
            for (const auto& w : WeaponDef::Defaults()) if (w.category == "pistol") return w;
            return WeaponDef::Defaults().front();
        }();
        return pistol;
    }

    void TestAimMath()
    {
        CHECK(Near(aim::AngularWidthDegrees(1.0, 10.0), 5.7248, 1e-3));
        CHECK(Near(aim::AngularWidthDegrees(2.0, 1.0), 90.0, 1e-9));
        CHECK(aim::AngularWidthDegrees(1.0, 0.0) == 180.0);

        CHECK(aim::FittsIndexOfDifficulty(0.0, 5.0) == 0.0);
        CHECK(Near(aim::FittsIndexOfDifficulty(5.0, 5.0), 1.0, 1e-12));
        CHECK(Near(aim::FittsIndexOfDifficulty(35.0, 5.0), 3.0, 1e-12));
        CHECK(aim::FittsIndexOfDifficulty(-3.0, 5.0) == 0.0);

        // Median miss radius of a 2-D Gaussian is sigma * sqrt(2 ln 2).
        CHECK(Near(aim::HitProbability(std::sqrt(2.0 * std::log(2.0)), 1.0), 0.5, 1e-12));
        CHECK(aim::HitProbability(1.0, 0.0) == 1.0);
        CHECK(aim::HitProbability(0.0, 1.0) == 0.0);
        CHECK(aim::HitProbability(2.0, 0.5) > aim::HitProbability(1.0, 0.5));

        CHECK(Near(aim::AngleToPointDegrees(glm::vec3(0), glm::vec3(0, 0, -1), glm::vec3(5, 0, 0)), 90.0, 1e-4));
        CHECK(Near(aim::AngleToPointDegrees(glm::vec3(0), glm::vec3(0, 0, -2), glm::vec3(0, 0, -9)), 0.0, 1e-4));
        CHECK(Near(aim::AngleToPointDegrees(glm::vec3(1, 1, 1), glm::vec3(0, 0, -1), glm::vec3(2, 1, 0)), 45.0, 1e-3));
    }

    void TestFittsFit()
    {
        std::vector<std::pair<double, double>> samples;
        for (int i = 0; i <= 10; ++i)
        {
            const double id = 0.5 * i;
            samples.push_back({ id, 0.11 + 0.14 * id });
        }
        FittsFit fit = FitFitts(samples);
        CHECK(fit.ok);
        CHECK(Near(fit.a, 0.11, 1e-9));
        CHECK(Near(fit.b, 0.14, 1e-9));
        CHECK(Near(fit.r2, 1.0, 1e-9));
        CHECK(fit.samples == 11);

        // Noisy data still lands near the truth with a lower R^2.
        for (std::size_t i = 0; i < samples.size(); ++i) samples[i].second += (i % 2 ? 0.02 : -0.02);
        fit = FitFitts(samples);
        CHECK(fit.ok && Near(fit.b, 0.14, 0.01) && fit.r2 < 1.0 && fit.r2 > 0.9);

        CHECK(!FitFitts({}).ok);
        CHECK(!FitFitts({ { 1.0, 0.3 } }).ok);
        CHECK(!FitFitts({ { 2.0, 0.3 }, { 2.0, 0.5 } }).ok); // no spread in ID
    }

    void TestDifficultyScale()
    {
        CHECK(Near(DifficultyFromPace(0.45), 1.0, 1e-12));
        CHECK(Near(DifficultyFromPace(4.0), 10.0, 1e-12));
        CHECK(DifficultyFromPace(0.1) == 1.0);
        CHECK(DifficultyFromPace(30.0) == 10.0);
        CHECK(DifficultyFromPace(1.0) < DifficultyFromPace(1.5));
        CHECK(RatingFor(2.0) == "Easy");
        CHECK(RatingFor(4.0) == "Moderate");
        CHECK(RatingFor(6.0) == "Hard");
        CHECK(RatingFor(8.5) == "Expert");

        const AimProfile casual = AimProfile::Preset("Casual");
        const AimProfile expert = AimProfile::Preset("expert");
        CHECK(casual.name == "Casual" && expert.name == "Expert");
        CHECK(AimProfile::Preset("unknown").name == "Regular");
        CHECK(casual.reactionMean > expert.reactionMean && casual.aimSdDegrees > expert.aimSdDegrees);
    }

    void TestBuildDrillModel()
    {
        nlohmann::json objects = nlohmann::json::array();
        objects.push_back(Box("Plate", { 0, 2, -10 }, 1.2f, 0.8f, nlohmann::json::array({ Target("generic", "a") })));
        objects.push_back(Box("Runner", { 4, 2, -12 }, 1.0f, 1.0f, nlohmann::json::array({
            Target("moving", "a"),
            { { "type", "MovingTargetComponent" }, { "pointA", { { "x", -3 }, { "y", 0 }, { "z", 0 } } },
              { "pointB", { { "x", 3 }, { "y", 0 }, { "z", 0 } } }, { "speed", 4.0 } } })));
        nlohmann::json parent = { { "name", "Rack" }, { "position", { { "x", -5 }, { "y", 1 }, { "z", -8 } } },
                                  { "components", nlohmann::json::array() }, { "children", nlohmann::json::array() } };
        nlohmann::json disc = { { "name", "Gong" }, { "position", { { "x", 1 }, { "y", 1 }, { "z", 0 } } },
                                { "scale", { { "x", 2 }, { "y", 2 }, { "z", 1 } } },
                                { "components", nlohmann::json::array({
                                    { { "type", "MeshComponent" }, { "mesh", { { "type", "disc" }, { "radius", 0.25 } } } },
                                    Target("redTarget", "a", 100.0f) }) } };
        parent["children"].push_back(disc);
        objects.push_back(parent);
        objects.push_back({ { "name", "Poster" }, { "position", { { "x", 0 }, { "y", 3 }, { "z", -20 } } },
                            { "scale", { { "x", 1.5 }, { "y", 0.9 }, { "z", 1 } } },
                            { "components", nlohmann::json::array({ Target("cube", "b") }) } });
        objects.push_back(Box("Crate", { 2, 1, -6 }, 1.0f, 1.0f, nlohmann::json::array({
            { { "type", "KnockTargetComponent" }, { "tag", "push" } } })));
        objects.push_back({ { "name", "Exit" }, { "position", { { "x", 10 }, { "y", 2 }, { "z", -20 } } },
                            { "components", nlohmann::json::array({ { { "type", "ReachZoneComponent" }, { "tag", "exit" } } }) } });

        const nlohmann::json drillJson = {
            { "id", "synthetic" }, { "name", "Synthetic" }, { "targetTime", 20.0 },
            { "playerStart", { { "x", 0 }, { "y", 2 }, { "z", 6 } } },
            { "objectives", nlohmann::json::array({
                { { "type", "shoot" }, { "amount", 3 }, { "tag", "a" } },
                { { "type", "shoot" }, { "amount", 1 }, { "targetKind", "moving" } },
                { { "type", "knock" }, { "amount", 1 }, { "tag", "push" } },
                { { "type", "reach" }, { "amount", 5 }, { "tag", "exit" } },
                { { "type", "finish" } } }) },
            { "objects", objects } };
        const DrillDoc doc = DrillDoc::FromJson(drillJson);
        const DrillModel m = BuildDrillModel(doc);

        CHECK(m.drillName == "Synthetic");
        CHECK(m.eye == glm::vec3(0, 2, 6));
        CHECK(m.targets.size() == 5);
        CHECK(m.zones.size() == 1 && m.zones[0].tag == "exit" && m.zones[0].position == glm::vec3(10, 2, -20));
        CHECK(m.needs.size() == 4);              // finish is not an engagement
        CHECK(m.needs[1].kind == "MovingTarget"); // normalised like the runtime
        CHECK(m.needs[3].type == "reach" && m.needs[3].amount == 1);

        auto find = [&m](const std::string& name) -> const TargetModel* {
            for (const auto& t : m.targets) if (t.name == name) return &t;
            return nullptr;
        };
        const TargetModel* plate = find("Plate");
        const TargetModel* runner = find("Runner");
        const TargetModel* gong = find("Gong");
        const TargetModel* poster = find("Poster");
        const TargetModel* crate = find("Crate");
        CHECK(plate && runner && gong && poster && crate);
        if (!(plate && runner && gong && poster && crate)) return;

        CHECK(Near(plate->width, 0.8, 1e-6));             // smallest face extent
        CHECK(!plate->moving && plate->tag == "a");
        CHECK(runner->moving && runner->kind == "MovingTarget");
        CHECK(Near(runner->path.Sample(0.0f).x, -3.0, 1e-5)); // offsets from its own position
        CHECK(gong->position == glm::vec3(-4, 2, -8));     // parent + child
        CHECK(Near(gong->width, 1.0, 1e-6));               // disc radius 0.25 scaled x2
        CHECK(gong->kind == "RedTarget" && gong->health == 100.0f);
        CHECK(Near(poster->width, 0.9, 1e-6));             // no mesh: estimated from scale
        CHECK(crate->knock && crate->kind == "Knock" && crate->tag == "push");
        const bool notedPoster = std::any_of(m.notes.begin(), m.notes.end(),
            [](const std::string& n) { return n.find("Poster") != std::string::npos; });
        CHECK(notedPoster);

        // Absolute waypoints are converted to offsets.
        nlohmann::json absolute = Box("Abs", { 10, 2, -10 }, 1.0f, 1.0f, nlohmann::json::array({ Target(),
            { { "type", "MovingTargetComponent" }, { "relative", false },
              { "points", nlohmann::json::array({ { { "x", 10 }, { "y", 2 }, { "z", -10 } }, { { "x", 14 }, { "y", 2 }, { "z", -10 } } }) } } }));
        DrillDoc absDoc;
        absDoc.content = nlohmann::json::array({ absolute });
        const DrillModel am = BuildDrillModel(absDoc);
        CHECK(am.targets.size() == 1 && am.targets[0].moving);
        if (!am.targets.empty())
        {
            CHECK(Near(glm::length(am.targets[0].path.Sample(0.0f)), 0.0, 1e-5));
        }

        // Course-layer targets are live in every drill; the editor's DrillRoot layer is skipped.
        nlohmann::json course = nlohmann::json::array();
        course.push_back(Box("EnvPlate", { 0, 2, -15 }, 1.0f, 1.0f, nlohmann::json::array({ Target() })));
        course.push_back({ { "name", "DrillRoot" }, { "components", nlohmann::json::array() },
                           { "children", nlohmann::json::array({ Box("Dup", { 0, 2, -5 }, 1, 1, nlohmann::json::array({ Target() })) }) } });
        const DrillModel withCourse = BuildDrillModel(doc, course);
        CHECK(withCourse.targets.size() == m.targets.size() + 1);
        CHECK(std::none_of(withCourse.targets.begin(), withCourse.targets.end(),
                           [](const TargetModel& t) { return t.name == "Dup"; }));
        DrillDoc untagged;
        untagged.objectives.push_back({ "shoot", "", 1, "", "" });
        const DrillAnalysis envOnly = AnalyzeDrill(BuildDrillModel(untagged, course), Pistol(), MovementSettings{}, AimProfile{}, 50, 1);
        CHECK(envOnly.completedRuns == 50);          // an untagged objective can use the course target
        untagged.objectives[0].tag = "elsewhere";
        CHECK(AnalyzeDrill(BuildDrillModel(untagged, course), Pistol(), MovementSettings{}, AimProfile{}, 50, 1).completedRuns == 0);

        // The whole synthetic drill is finishable and the knock + walk add time.
        const DrillAnalysis a = AnalyzeDrill(m, Pistol(), MovementSettings{}, AimProfile{}, 800, 3);
        CHECK(a.completedRuns == a.runs);
        CHECK(a.engagementsRequired == 5); // Plate, Runner, Gong (3 of tag a) + crate + exit; Poster unused
        bool posterSkipped = false;
        for (const auto& r : a.targets) if (r.name == "Poster") posterSkipped = r.engagedShare == 0.0;
        CHECK(posterSkipped);
        bool gongNeedsThree = false;
        for (const auto& r : a.targets) if (r.name == "Gong") gongNeedsThree = r.meanShots >= 3.0;
        CHECK(gongNeedsThree); // 100 health / 34 damage
    }

    void TestAnalysisShapeAndDeterminism()
    {
        const DrillModel m = GalleryModel(0.8f, 15.0f);
        const DrillAnalysis a = AnalyzeDrill(m, Pistol(), MovementSettings{}, AimProfile{}, 1500, 11);
        const DrillAnalysis b = AnalyzeDrill(m, Pistol(), MovementSettings{}, AimProfile{}, 1500, 11);
        const DrillAnalysis c = AnalyzeDrill(m, Pistol(), MovementSettings{}, AimProfile{}, 1500, 12);

        CHECK(a.runs == 1500 && a.completedRuns == 1500);
        CHECK(a.p10 <= a.p25 && a.p25 <= a.p50 && a.p50 <= a.p75 && a.p75 <= a.p90);
        CHECK(a.p10 > 0.0);
        CHECK(a.histogram.size() == 24);
        CHECK(std::accumulate(a.histogram.begin(), a.histogram.end(), 0) == 1500);
        CHECK(a.histogramMin <= a.p10 && a.histogramMax >= a.p90);
        CHECK(a.recommendedPar >= a.p50 && a.recommendedPar - a.p50 <= 0.5);
        CHECK(std::fmod(a.recommendedPar * 2.0, 1.0) == 0.0);
        CHECK(a.engagementsRequired == 6);
        CHECK(a.expectedAccuracy > 0.3 && a.expectedAccuracy <= 1.0);
        CHECK(a.difficulty >= 1.0 && a.difficulty <= 10.0 && !a.rating.empty());
        CHECK(a.targets.size() == 6);
        bool sorted = true;
        for (std::size_t i = 1; i < a.targets.size(); ++i)
        {
            sorted = sorted && a.targets[i - 1].meanSeconds * a.targets[i - 1].engagedShare >=
                               a.targets[i].meanSeconds * a.targets[i].engagedShare;
        }
        CHECK(sorted);

        // Same seed -> identical result; another seed -> a different sample.
        CHECK(a.p50 == b.p50 && a.p90 == b.p90 && a.histogram == b.histogram && a.expectedAccuracy == b.expectedAccuracy);
        CHECK(a.p50 != c.p50 || a.histogram != c.histogram);
        // ...but the estimate itself is stable.
        CHECK(std::fabs(a.p50 - c.p50) < 0.05 * a.p50);
    }

    void TestMonotonicity()
    {
        const WeaponDef& w = Pistol();
        const MovementSettings mv;
        const AimProfile regular;
        auto p50 = [&](const DrillModel& m, const AimProfile& p = AimProfile{}) {
            return AnalyzeDrill(m, w, mv, p, 1500, 5).p50;
        };

        // Smaller targets take longer and are hit less often.
        const DrillAnalysis big = AnalyzeDrill(GalleryModel(1.2f, 15.0f), w, mv, regular, 1500, 5);
        const DrillAnalysis small = AnalyzeDrill(GalleryModel(0.3f, 15.0f), w, mv, regular, 1500, 5);
        CHECK(small.p50 > big.p50);
        CHECK(small.expectedAccuracy < big.expectedAccuracy);
        CHECK(small.difficulty > big.difficulty);

        // The same targets farther away are harder.
        CHECK(p50(GalleryModel(0.8f, 30.0f)) > p50(GalleryModel(0.8f, 10.0f)));

        // More targets take longer.
        CHECK(p50(GalleryModel(0.8f, 15.0f, 10)) > p50(GalleryModel(0.8f, 15.0f, 4)));

        // A fast mover is missed more than a still one.
        const DrillAnalysis still = AnalyzeDrill(SingleTargetModel(0.8f, 15.0f), w, mv, regular, 3000, 5);
        const DrillAnalysis fast = AnalyzeDrill(SingleTargetModel(0.8f, 15.0f, 8.0f), w, mv, regular, 3000, 5);
        CHECK(fast.expectedAccuracy < still.expectedAccuracy);
        CHECK(fast.targets[0].angularSpeedDegreesPerSecond > 10.0);
        CHECK(still.targets[0].angularSpeedDegreesPerSecond == 0.0);

        // Better shooters are faster.
        const DrillModel g = GalleryModel(0.8f, 15.0f);
        CHECK(p50(g, AimProfile::Preset("Expert")) < p50(g, AimProfile::Preset("Regular")));
        CHECK(p50(g, AimProfile::Preset("Regular")) < p50(g, AimProfile::Preset("Casual")));

        // Health costs shots: 100 hp at 34 damage is 3 hits.
        const DrillAnalysis tough = AnalyzeDrill(SingleTargetModel(1.0f, 10.0f, 0.0f, 100.0f), w, mv, regular, 1000, 5);
        CHECK(tough.targets[0].meanShots >= 3.0);
        CHECK(tough.p50 > AnalyzeDrill(SingleTargetModel(1.0f, 10.0f), w, mv, regular, 1000, 5).p50);

        // A pre-aimed single big target is roughly reaction + one small correction.
        const DrillAnalysis trivial = AnalyzeDrill(SingleTargetModel(2.0f, 5.0f), w, mv, regular, 2000, 5);
        CHECK(trivial.p50 > 0.3 && trivial.p50 < 0.6);
        CHECK(trivial.difficulty == 1.0 && trivial.rating == "Easy");
    }

    void TestReachAndImpossibleObjectives()
    {
        DrillModel m;
        m.eye = glm::vec3(0, 2, 0);
        m.zones.push_back({ "Exit", "exit", glm::vec3(0, 2, -21) });
        m.needs.push_back({ "reach", "", "exit", 1 });
        MovementSettings mv;
        mv.moveSpeed = 7.0f;
        const DrillAnalysis walk = AnalyzeDrill(m, Pistol(), mv, AimProfile{}, 500, 1);
        CHECK(walk.completedRuns == walk.runs);
        CHECK(walk.p50 > 3.0 && walk.p50 < 4.2); // 21 m at 7 m/s, plus reaction and slack

        mv.moveSpeed = 3.5f;
        CHECK(AnalyzeDrill(m, Pistol(), mv, AimProfile{}, 500, 1).p50 > walk.p50 + 2.5);

        // A reach objective whose zone does not exist cannot be finished.
        m.needs[0].tag = "nowhere";
        const DrillAnalysis lost = AnalyzeDrill(m, Pistol(), mv, AimProfile{}, 200, 1);
        CHECK(lost.completedRuns == 0);

        // Asking for more hits than there are targets is reported.
        DrillModel greedy = GalleryModel(0.8f, 12.0f, 2);
        greedy.needs[0].amount = 5;
        const DrillAnalysis g = AnalyzeDrill(greedy, Pistol(), MovementSettings{}, AimProfile{}, 300, 1);
        CHECK(g.completedRuns == 0);
        const bool noted = std::any_of(g.notes.begin(), g.notes.end(),
            [](const std::string& n) { return n.find("ask for more") != std::string::npos; });
        CHECK(noted);

        // Kind filters: two cubes do not satisfy "shoot 1 red".
        DrillModel kinds = GalleryModel(0.8f, 12.0f, 2);
        for (auto& t : kinds.targets) t.kind = "Cube";
        kinds.needs[0] = { "shoot", "RedTarget", "", 1 };
        CHECK(AnalyzeDrill(kinds, Pistol(), MovementSettings{}, AimProfile{}, 100, 1).completedRuns == 0);
        kinds.targets[1].kind = "RedTarget";
        const DrillAnalysis one = AnalyzeDrill(kinds, Pistol(), MovementSettings{}, AimProfile{}, 100, 1);
        CHECK(one.completedRuns == 100 && one.engagementsRequired == 1);
    }

    void TestPlausibilityFlags()
    {
        // A strong human run: nothing to flag.
        const nlohmann::json human = { { "shots", 60 }, { "hits", 52 }, { "accuracy", 0.8667 }, { "kills", 20 },
                                       { "medianReactionSeconds", 0.24 }, { "medianTimeBetweenKillsSeconds", 0.55 } };
        CHECK(PlausibilityFlags(human).empty());

        // The recording bot: 70 ms reactions.
        const nlohmann::json bot = { { "shots", 34 }, { "hits", 31 }, { "accuracy", 0.9118 }, { "kills", 18 },
                                     { "medianReactionSeconds", 0.067 }, { "medianTimeBetweenKillsSeconds", 0.208 } };
        const auto botFlags = PlausibilityFlags(bot);
        CHECK(botFlags.size() == 1 && botFlags[0].find("reaction") != std::string::npos);

        // Perfect accuracy needs enough shots to mean anything.
        nlohmann::json laser = human;
        laser["accuracy"] = 1.0;
        CHECK(PlausibilityFlags(laser).size() == 1);
        laser["shots"] = 12;
        CHECK(PlausibilityFlags(laser).empty());

        // Kill cadence and reaction only count with enough samples.
        nlohmann::json burst = human;
        burst["medianTimeBetweenKillsSeconds"] = 0.09;
        CHECK(PlausibilityFlags(burst).size() == 1);
        burst["kills"] = 2;
        burst["medianReactionSeconds"] = 0.05;
        CHECK(PlausibilityFlags(burst).empty());

        CHECK(PlausibilityFlags(nlohmann::json()).empty());
        PlausibilityLimits strict;
        strict.minMedianReactionSeconds = 0.30;
        CHECK(PlausibilityFlags(human, strict).size() == 1);
    }

    void TestBundledDrills()
    {
        std::cout << std::fixed << std::setprecision(2);
        for (const char* id : { "drill01", "drill02", "drill03" })
        {
            const std::string path = std::string(GD_SOURCE_DIR) + "/assets/drills/" + id + ".json";
            std::ifstream in(path);
            CHECK(in.good());
            if (!in.good()) continue;
            std::stringstream text;
            text << in.rdbuf();
            const DrillDoc doc = DrillDoc::FromJson(nlohmann::json::parse(text.str()));
            const DrillModel m = BuildDrillModel(doc);
            CHECK(!m.targets.empty());
            const auto start = std::chrono::steady_clock::now();
            const DrillAnalysis a = AnalyzeDrill(m, Pistol(), MovementSettings{}, AimProfile{}, 2000, 1);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            CHECK(a.completedRuns == a.runs);       // every bundled drill is finishable
            CHECK(a.p50 > 1.0 && a.p50 < 120.0);
            std::cout << "  " << id << ": " << m.targets.size() << " targets, " << a.engagementsRequired
                      << " engagements, p10 " << a.p10 << " s, p50 " << a.p50 << " s, p90 " << a.p90
                      << " s, accuracy " << a.expectedAccuracy * 100.0 << "%, difficulty " << a.difficulty
                      << " (" << a.rating << "), par " << a.recommendedPar << " s (authored " << doc.targetTimeSeconds
                      << " s) - 2000 runs in " << ms << " ms\n";
        }

        // drill03 mixes every objective type: 8 tagged hits (3 of them movers), 3 knocks and a walk.
        std::ifstream in(std::string(GD_SOURCE_DIR) + "/assets/drills/drill03.json");
        if (in.good())
        {
            std::stringstream text;
            text << in.rdbuf();
            const DrillModel m = BuildDrillModel(DrillDoc::FromJson(nlohmann::json::parse(text.str())));
            const DrillAnalysis a = AnalyzeDrill(m, Pistol(), MovementSettings{}, AimProfile{}, 500, 1);
            CHECK(a.engagementsRequired == 12);
            const int movers = static_cast<int>(std::count_if(m.targets.begin(), m.targets.end(),
                [](const TargetModel& t) { return t.moving; }));
            CHECK(movers == 3);
        }
    }
}

int main()
{
    TestAimMath();
    TestFittsFit();
    TestDifficultyScale();
    TestBuildDrillModel();
    TestAnalysisShapeAndDeterminism();
    TestMonotonicity();
    TestReachAndImpossibleObjectives();
    TestPlausibilityFlags();
    TestBundledDrills();

    std::cout << "analysis_tests: " << (g_checks - g_failures) << '/' << g_checks << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
