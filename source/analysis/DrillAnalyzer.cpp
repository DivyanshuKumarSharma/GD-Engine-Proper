#include "analysis/DrillAnalyzer.h"

#include "analysis/AimMath.h"
#include "course/GameEvent.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <numeric>
#include <random>
#include <sstream>

namespace game::analysis
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846;
        constexpr int kHistogramBins = 24;
        constexpr int kKnockShots = 2; // pushes needed to topple / shove a knock target (heuristic)

        glm::vec3 Vec3(const nlohmann::json& j, const char* key, const glm::vec3& fallback)
        {
            if (!j.contains(key) || !j[key].is_object())
            {
                return fallback;
            }
            const auto& v = j[key];
            return glm::vec3(v.value("x", fallback.x), v.value("y", fallback.y), v.value("z", fallback.z));
        }

        std::string Lower(std::string s)
        {
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return s;
        }

        // Same normalisation the runtime uses, so "red" and "redTarget" agree.
        std::string NormalisedKind(const std::string& authored)
        {
            return ToString(TargetKindFromString(authored));
        }

        // Smallest visible extent of a mesh (the size that decides whether a
        // shot lands), scaled. Returns <= 0 when the mesh kind is unknown.
        float MeshWidth(const nlohmann::json& meshComponent, const glm::vec3& scale)
        {
            const auto mesh = meshComponent.value("mesh", nlohmann::json::object());
            const std::string type = Lower(mesh.value("type", std::string()));
            const float sx = std::fabs(scale.x), sy = std::fabs(scale.y);
            if (type == "box" || type == "cube")
            {
                return std::min(mesh.value("x", 1.0f) * sx, mesh.value("y", 1.0f) * sy);
            }
            if (type == "quad" || type == "square" || type == "plane")
            {
                return std::min(mesh.value("width", 1.0f) * sx, mesh.value("height", 1.0f) * sy);
            }
            if (type == "disc" || type == "circle" || type == "sphere" || type == "cylinder")
            {
                return 2.0f * mesh.value("radius", 0.5f) * std::min(sx, sy);
            }
            if (type == "triangle" || type == "polygon" || type == "ngon")
            {
                // Inscribed-circle diameter of a regular polygon of circumradius R.
                const int sides = type == "triangle" ? 3 : std::max(3, mesh.value("sides", 6));
                const float r = mesh.value("radius", 0.5f);
                return 2.0f * r * static_cast<float>(std::cos(kPi / sides)) * std::min(sx, sy);
            }
            return -1.0f;
        }

        void CollectObjects(const nlohmann::json& object, const glm::vec3& parentPosition, DrillModel& model)
        {
            if (!object.is_object())
            {
                return;
            }
            const glm::vec3 position = parentPosition + Vec3(object, "position", glm::vec3(0.0f));
            const glm::vec3 scale = Vec3(object, "scale", glm::vec3(1.0f));
            const std::string name = object.value("name", std::string("(unnamed)"));

            const nlohmann::json* target = nullptr;
            const nlohmann::json* knock = nullptr;
            const nlohmann::json* zone = nullptr;
            const nlohmann::json* mover = nullptr;
            const nlohmann::json* mesh = nullptr;
            if (object.contains("components") && object["components"].is_array())
            {
                for (const auto& c : object["components"])
                {
                    const std::string type = c.value("type", std::string());
                    if (type == "TargetComponent") target = &c;
                    else if (type == "KnockTargetComponent") knock = &c;
                    else if (type == "ReachZoneComponent") zone = &c;
                    else if (type == "MovingTargetComponent") mover = &c;
                    else if (type == "MeshComponent") mesh = &c;
                }
            }

            if (zone)
            {
                model.zones.push_back({ name, zone->value("tag", std::string()), position });
            }
            if (target || knock)
            {
                TargetModel t;
                t.name = name;
                t.position = position;
                t.knock = target == nullptr;
                t.kind = t.knock ? std::string("Knock") : NormalisedKind(target->value("kind", std::string("generic")));
                t.tag = (target ? target : knock)->value("tag", std::string());
                t.health = target ? std::max(0.0f, target->value("health", 0.0f)) : 0.0f;
                t.width = mesh ? MeshWidth(*mesh, scale) : -1.0f;
                if (t.width <= 0.0f)
                {
                    t.width = std::max(0.2f, std::min(std::fabs(scale.x), std::fabs(scale.y)));
                    model.notes.push_back(name + ": size estimated from its scale (imported model or image)");
                }
                if (mover)
                {
                    std::vector<glm::vec3> points;
                    if (mover->contains("points") && (*mover)["points"].is_array())
                    {
                        for (const auto& p : (*mover)["points"])
                        {
                            points.emplace_back(p.value("x", 0.0f), p.value("y", 0.0f), p.value("z", 0.0f));
                        }
                    }
                    else if (mover->contains("pointA") || mover->contains("pointB"))
                    {
                        points = { Vec3(*mover, "pointA", glm::vec3(0.0f)), Vec3(*mover, "pointB", glm::vec3(0.0f)) };
                    }
                    if (!mover->value("relative", true))
                    {
                        for (auto& p : points) p -= position; // absolute waypoints -> offsets
                    }
                    if (points.size() >= 2)
                    {
                        t.moving = true;
                        t.path.Configure(points, PathPlaybackFromString(mover->value("playback", std::string("pingpong"))),
                                         mover->value("speed", 2.0f), mover->value("easing", true),
                                         mover->value("startDelay", 0.0f));
                    }
                    else if (mover->contains("navigation"))
                    {
                        model.notes.push_back(name + ": navigation-driven motion is modelled as stationary");
                    }
                }
                model.targets.push_back(std::move(t));
            }

            if (object.contains("children") && object["children"].is_array())
            {
                for (const auto& child : object["children"])
                {
                    CollectObjects(child, position, model);
                }
            }
        }

        struct Need
        {
            const ObjectiveNeed* def = nullptr;
            int remaining = 0;
        };

        // Mirrors ShootObjective / KnockObjective acceptance.
        bool Accepts(const ObjectiveNeed& need, const TargetModel& target)
        {
            if (!need.tag.empty() && need.tag != target.tag)
            {
                return false;
            }
            if (need.type == "knock")
            {
                return target.knock;
            }
            if (need.type == "shoot")
            {
                return !target.knock && (need.kind == "Generic" || need.kind == target.kind);
            }
            return false;
        }

        double Percentile(const std::vector<double>& sorted, double q)
        {
            if (sorted.empty()) return 0.0;
            const double pos = q * static_cast<double>(sorted.size() - 1);
            const std::size_t lo = static_cast<std::size_t>(std::floor(pos));
            const std::size_t hi = std::min(sorted.size() - 1, lo + 1);
            return sorted[lo] + (sorted[hi] - sorted[lo]) * (pos - static_cast<double>(lo));
        }

        glm::vec3 TargetPosition(const TargetModel& t, double seconds)
        {
            return t.moving ? t.position + t.path.Sample(static_cast<float>(seconds)) : t.position;
        }

        // Angular speed (deg/s) of a target as seen from `eye`.
        double AngularSpeed(const TargetModel& t, const glm::vec3& eye, double seconds)
        {
            if (!t.moving)
            {
                return 0.0;
            }
            const double h = 0.05;
            const glm::vec3 a = TargetPosition(t, seconds);
            const glm::vec3 b = TargetPosition(t, seconds + h);
            return aim::AngleToPointDegrees(eye, a - eye, b) / h;
        }

        std::string Percent(double v)
        {
            std::ostringstream s;
            s << std::fixed << std::setprecision(1) << v * 100.0 << "%";
            return s.str();
        }
    }

    AimProfile AimProfile::Preset(const std::string& name)
    {
        AimProfile p;
        const std::string n = Lower(name);
        if (n == "casual")
        {
            p.name = "Casual";
            p.reactionMean = 0.35; p.reactionSd = 0.07;
            p.fittsA = 0.18; p.fittsB = 0.17; p.timeNoise = 0.24;
            p.aimSdDegrees = 0.45; p.trackingLagSeconds = 0.11; p.minShotInterval = 0.16;
            p.searchSeconds = 0.28;
        }
        else if (n == "expert")
        {
            p.name = "Expert";
            p.reactionMean = 0.22; p.reactionSd = 0.035;
            p.fittsA = 0.08; p.fittsB = 0.09; p.timeNoise = 0.13;
            p.aimSdDegrees = 0.18; p.trackingLagSeconds = 0.05; p.minShotInterval = 0.08;
            p.searchSeconds = 0.14;
        }
        return p;
    }

    DrillModel BuildDrillModel(const DrillDoc& drill, const nlohmann::json& courseObjects)
    {
        DrillModel model;
        model.drillName = drill.name;
        model.eye = drill.playerStart;
        for (const auto& o : drill.objectives)
        {
            const std::string type = Lower(o.type);
            if (type == "shoot" || type == "knock" || type == "reach")
            {
                ObjectiveNeed need;
                need.type = type;
                need.kind = type == "shoot" ? NormalisedKind(o.targetKind) : std::string();
                need.tag = o.tag;
                need.amount = type == "reach" ? 1 : std::max(1, o.amount);
                model.needs.push_back(need);
            }
        }
        if (drill.content.is_array())
        {
            for (const auto& object : drill.content)
            {
                CollectObjects(object, glm::vec3(0.0f), model);
            }
        }
        if (courseObjects.is_array())
        {
            const std::size_t before = model.targets.size();
            for (const auto& object : courseObjects)
            {
                if (object.is_object() && object.value("name", std::string()) != "DrillRoot")
                {
                    CollectObjects(object, glm::vec3(0.0f), model);
                }
            }
            if (model.targets.size() > before)
            {
                model.notes.push_back(std::to_string(model.targets.size() - before) +
                                      " target(s) from the course layer are included (live in every drill)");
            }
        }
        const bool anyKnock = std::any_of(model.targets.begin(), model.targets.end(),
                                          [](const TargetModel& t) { return t.knock; });
        if (anyKnock)
        {
            model.notes.push_back("Knock targets are modelled as two shots each; heavy or far pushes take longer");
        }
        if (!model.zones.empty())
        {
            model.notes.push_back("Reach zones are timed as a straight walk; walls and jumps add time");
        }
        return model;
    }

    double DifficultyFromPace(double secondsPerEngagement)
    {
        const double lo = 0.45, hi = 4.0;
        const double x = std::log2(std::max(secondsPerEngagement, 1e-3) / lo) / std::log2(hi / lo);
        return std::clamp(1.0 + 9.0 * x, 1.0, 10.0);
    }

    std::string RatingFor(double difficulty)
    {
        if (difficulty < 3.0) return "Easy";
        if (difficulty < 5.0) return "Moderate";
        if (difficulty < 7.0) return "Hard";
        return "Expert";
    }

    DrillAnalysis AnalyzeDrill(const DrillModel& model, const WeaponDef& weapon, const MovementSettings& movement,
                               const AimProfile& profile, int runs, std::uint32_t seed)
    {
        DrillAnalysis out;
        out.runs = std::max(1, runs);
        out.notes = model.notes;

        std::mt19937 rng(seed);
        std::normal_distribution<double> gauss(0.0, 1.0);
        std::uniform_real_distribution<double> uniform(0.0, 1.0);

        const bool automatic = weapon.fireMode == "auto";
        const double fireInterval = std::max(1e-3, static_cast<double>(weapon.FireInterval()));
        const double shotInterval = automatic ? fireInterval : std::max(fireInterval, profile.minShotInterval);
        const int magazine = std::max(1, weapon.magazine);
        const double damage = std::max(1e-3, static_cast<double>(weapon.damage));
        const double moveSpeed = std::max(0.5, static_cast<double>(movement.moveSpeed));
        const double spreadSd = 0.5 * std::max(0.0, static_cast<double>(weapon.spreadDegrees));

        struct Accum { double seconds = 0, shots = 0, p = 0, width = 0, speed = 0; int engaged = 0; };
        std::vector<Accum> perTarget(model.targets.size());

        std::vector<double> times;
        times.reserve(static_cast<std::size_t>(out.runs));
        double shotsSum = 0.0, hitsSum = 0.0, engagementsSum = 0.0;
        std::vector<bool> warnedUnhittable(model.targets.size(), false);

        for (int run = 0; run < out.runs; ++run)
        {
            std::vector<Need> needs;
            for (const auto& n : model.needs) needs.push_back({ &n, n.amount });
            std::vector<bool> alive(model.targets.size(), true);

            double t = std::max(0.12, profile.reactionMean + profile.reactionSd * gauss(rng));
            glm::vec3 eye = model.eye;
            glm::vec3 aimDir(0.0f, 0.0f, -1.0f);
            bool preAimed = true; // the countdown lets the shooter line up the first target
            int ammo = magazine;
            int engagements = 0;
            bool stuck = false;

            auto open = [&](const std::string& type) {
                return std::any_of(needs.begin(), needs.end(),
                    [&](const Need& n) { return n.remaining > 0 && n.def->type == type; });
            };
            auto useful = [&](const TargetModel& target) {
                return std::any_of(needs.begin(), needs.end(),
                    [&](const Need& n) { return n.remaining > 0 && Accepts(*n.def, target); });
            };

            for (int guard = 0; guard < 512; ++guard)
            {
                const bool shootingLeft = open("shoot") || open("knock");
                if (!shootingLeft && !open("reach"))
                {
                    break;
                }

                // Pick the target quickest to acquire from the current aim.
                int best = -1;
                double bestCost = 1e18;
                for (std::size_t i = 0; i < model.targets.size(); ++i)
                {
                    if (!alive[i] || !useful(model.targets[i])) continue;
                    const glm::vec3 p = TargetPosition(model.targets[i], t);
                    const double d = std::max(0.1, static_cast<double>(glm::length(p - eye)));
                    const double w = aim::AngularWidthDegrees(model.targets[i].width, d);
                    const double cost = aim::FittsIndexOfDifficulty(aim::AngleToPointDegrees(eye, aimDir, p), w);
                    if (cost < bestCost) { bestCost = cost; best = static_cast<int>(i); }
                }

                if (best < 0)
                {
                    if (shootingLeft)
                    {
                        stuck = true; // objectives want more than the drill holds
                        break;
                    }
                    // Only reach objectives remain: turn and walk to the matching zone.
                    auto reach = std::find_if(needs.begin(), needs.end(),
                        [](const Need& n) { return n.remaining > 0 && n.def->type == "reach"; });
                    const ZoneModel* zone = nullptr;
                    for (const auto& z : model.zones)
                    {
                        if (reach->def->tag.empty() || reach->def->tag == z.tag) { zone = &z; break; }
                    }
                    if (!zone)
                    {
                        stuck = true;
                        break;
                    }
                    const glm::vec3 flat(zone->position.x - eye.x, 0.0f, zone->position.z - eye.z);
                    const double turn = aim::AngleToPointDegrees(glm::vec3(0.0f), glm::vec3(aimDir.x, 0.0f, aimDir.z), flat);
                    t += profile.fittsA + profile.fittsB * aim::FittsIndexOfDifficulty(turn, 20.0);
                    t += 1.12 * glm::length(flat) / moveSpeed; // acceleration and small detours
                    if (glm::length(flat) > 1e-4f) aimDir = flat;
                    eye = glm::vec3(zone->position.x, eye.y, zone->position.z);
                    reach->remaining = 0;
                    ++engagements;
                    continue;
                }

                const TargetModel& target = model.targets[static_cast<std::size_t>(best)];
                const double start = t;
                glm::vec3 p = TargetPosition(target, t);
                double distance = std::max(0.1, static_cast<double>(glm::length(p - eye)));
                const double theta = preAimed ? 0.0 : aim::AngleToPointDegrees(eye, aimDir, p);
                preAimed = false;

                if (theta > profile.centralViewDegrees)
                {
                    t += profile.searchSeconds * std::exp(profile.timeNoise * gauss(rng));
                }
                const double id = aim::FittsIndexOfDifficulty(theta, aim::AngularWidthDegrees(target.width, distance));
                t += (profile.fittsA + profile.fittsB * id) * std::exp(profile.timeNoise * gauss(rng));

                p = TargetPosition(target, t);
                distance = std::max(0.1, static_cast<double>(glm::length(p - eye)));
                const double width = aim::AngularWidthDegrees(target.width, distance);
                const double omega = AngularSpeed(target, eye, t);
                const double lagSd = 0.5 * omega * profile.trackingLagSeconds;
                const double sigma = std::sqrt(profile.aimSdDegrees * profile.aimSdDegrees + spreadSd * spreadSd + lagSd * lagSd);
                const double pHit = aim::HitProbability(0.5 * width, sigma);

                const int hitsNeeded = target.knock ? kKnockShots
                    : (target.health > 0.0f ? std::max(1, static_cast<int>(std::ceil(target.health / damage))) : 1);
                int hits = 0, shots = 0;
                while (hits < hitsNeeded && shots < 200)
                {
                    if (ammo <= 0)
                    {
                        t += weapon.reloadSeconds;
                        ammo = magazine;
                    }
                    ++shots;
                    --ammo;
                    if (uniform(rng) < pHit) ++hits;
                    else t += 0.35 * profile.fittsA; // re-centre after a visible miss
                    if (hits < hitsNeeded) t += shotInterval;
                }
                const std::size_t bi = static_cast<std::size_t>(best);
                if (hits < hitsNeeded && !warnedUnhittable[bi])
                {
                    warnedUnhittable[bi] = true;
                    out.notes.push_back(target.name + " is practically unhittable for this shooter (" + Percent(pHit) + " per shot)");
                }

                shotsSum += shots;
                hitsSum += hits;
                ++engagements;
                auto& acc = perTarget[bi];
                acc.seconds += t - start;
                acc.shots += shots;
                acc.p += pHit;
                acc.width += width;
                acc.speed += omega;
                ++acc.engaged;

                alive[bi] = false;
                aimDir = p - eye;
                for (auto& n : needs)
                {
                    if (n.remaining > 0 && Accepts(*n.def, target)) --n.remaining;
                }
            }

            if (!stuck)
            {
                ++out.completedRuns;
            }
            engagementsSum += engagements;
            times.push_back(t);
        }

        std::sort(times.begin(), times.end());
        out.p10 = Percentile(times, 0.10);
        out.p25 = Percentile(times, 0.25);
        out.p50 = Percentile(times, 0.50);
        out.p75 = Percentile(times, 0.75);
        out.p90 = Percentile(times, 0.90);
        out.mean = std::accumulate(times.begin(), times.end(), 0.0) / static_cast<double>(times.size());
        out.expectedAccuracy = shotsSum > 0.0 ? hitsSum / shotsSum : 0.0;
        out.engagementsRequired = static_cast<int>(std::lround(engagementsSum / out.runs));
        out.difficulty = DifficultyFromPace(out.p50 / std::max(1, out.engagementsRequired));
        out.rating = RatingFor(out.difficulty);
        out.recommendedPar = std::ceil(out.p50 * 2.0) / 2.0;

        out.histogramMin = times.front();
        out.histogramMax = std::max(times.back(), times.front() + 1e-3);
        out.histogram.assign(kHistogramBins, 0);
        for (double v : times)
        {
            const double u = (v - out.histogramMin) / (out.histogramMax - out.histogramMin);
            ++out.histogram[std::min<std::size_t>(kHistogramBins - 1, static_cast<std::size_t>(u * kHistogramBins))];
        }

        for (std::size_t i = 0; i < model.targets.size(); ++i)
        {
            const auto& a = perTarget[i];
            TargetReport r;
            r.name = model.targets[i].name;
            if (a.engaged > 0)
            {
                r.meanSeconds = a.seconds / a.engaged;
                r.meanShots = a.shots / a.engaged;
                r.hitProbability = a.p / a.engaged;
                r.angularWidthDegrees = a.width / a.engaged;
                r.angularSpeedDegreesPerSecond = a.speed / a.engaged;
            }
            r.engagedShare = static_cast<double>(a.engaged) / out.runs;
            out.targets.push_back(r);
        }
        std::stable_sort(out.targets.begin(), out.targets.end(), [](const TargetReport& a, const TargetReport& b) {
            return a.meanSeconds * a.engagedShare > b.meanSeconds * b.engagedShare;
        });

        if (out.completedRuns < out.runs)
        {
            out.notes.push_back("The objectives ask for more than the drill contains (" +
                                std::to_string(out.runs - out.completedRuns) + " of " + std::to_string(out.runs) +
                                " simulated runs could not finish) - check counts, kinds and tags");
        }
        for (const auto& r : out.targets)
        {
            if (r.engagedShare <= 0.0) continue;
            if (r.angularWidthDegrees > 0.0 && r.angularWidthDegrees < 1.0)
            {
                std::ostringstream s;
                s << std::fixed << std::setprecision(2) << r.name << " is only " << r.angularWidthDegrees
                  << " deg wide where it is engaged";
                out.notes.push_back(s.str());
            }
            if (r.angularSpeedDegreesPerSecond > 25.0)
            {
                std::ostringstream s;
                s << std::fixed << std::setprecision(0) << r.name << " crosses the view at "
                  << r.angularSpeedDegreesPerSecond << " deg/s - expect tracking misses";
                out.notes.push_back(s.str());
            }
        }
        return out;
    }

    FittsFit FitFitts(const std::vector<std::pair<double, double>>& samples)
    {
        FittsFit fit;
        fit.samples = static_cast<int>(samples.size());
        if (samples.size() < 2)
        {
            return fit;
        }
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        for (const auto& [x, y] : samples)
        {
            sx += x; sy += y; sxx += x * x; sxy += x * y;
        }
        const double n = static_cast<double>(samples.size());
        const double denom = n * sxx - sx * sx;
        if (std::fabs(denom) < 1e-12)
        {
            return fit;
        }
        fit.b = (n * sxy - sx * sy) / denom;
        fit.a = (sy - fit.b * sx) / n;
        const double mean = sy / n;
        double ssTot = 0, ssRes = 0;
        for (const auto& [x, y] : samples)
        {
            const double e = y - (fit.a + fit.b * x);
            ssRes += e * e;
            ssTot += (y - mean) * (y - mean);
        }
        fit.r2 = ssTot > 0.0 ? 1.0 - ssRes / ssTot : 1.0;
        fit.ok = true;
        return fit;
    }
}
