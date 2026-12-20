#pragma once

#include <nlohmann/json.hpp>

#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

// Re-simulation proves a score follows from the recorded inputs; it cannot
// prove a person produced those inputs. These checks look at the aim report
// re-derived during verification and flag statistics outside human limits,
// so a verified-but-suspicious run can be held for review instead of being
// trusted blindly. Thresholds are deliberately conservative (few false
// positives); they are review flags, not automatic bans.
namespace game::analysis
{
    struct PlausibilityLimits
    {
        double minMedianReactionSeconds = 0.12; // visual simple-reaction floor is ~0.15 s
        int minKillsForReaction = 3;
        double maxAccuracy = 0.98;
        int minShotsForAccuracy = 40;
        double minMedianKillIntervalSeconds = 0.15;
        int minKillsForInterval = 8;
    };

    inline std::vector<std::string> PlausibilityFlags(const nlohmann::json& report,
                                                      const PlausibilityLimits& limits = PlausibilityLimits{})
    {
        std::vector<std::string> flags;
        if (!report.is_object())
        {
            return flags;
        }
        const int shots = report.value("shots", 0);
        const int kills = report.value("kills", 0);
        const double accuracy = report.value("accuracy", 0.0);
        const double reaction = report.value("medianReactionSeconds", 0.0);
        const double interval = report.value("medianTimeBetweenKillsSeconds", 0.0);

        auto fmt = [](double v, int digits) {
            std::ostringstream s;
            s << std::fixed << std::setprecision(digits) << v;
            return s.str();
        };
        if (kills >= limits.minKillsForReaction && reaction > 0.0 && reaction < limits.minMedianReactionSeconds)
        {
            flags.push_back("median first-shot reaction " + fmt(reaction, 3) + " s is below the human floor (" +
                            fmt(limits.minMedianReactionSeconds, 2) + " s)");
        }
        if (shots >= limits.minShotsForAccuracy && accuracy > limits.maxAccuracy)
        {
            flags.push_back("accuracy " + fmt(accuracy * 100.0, 1) + "% over " + std::to_string(shots) + " shots");
        }
        if (kills >= limits.minKillsForInterval && interval > 0.0 && interval < limits.minMedianKillIntervalSeconds)
        {
            flags.push_back("median " + fmt(interval, 3) + " s between kills over " + std::to_string(kills) + " kills");
        }
        return flags;
    }
}
