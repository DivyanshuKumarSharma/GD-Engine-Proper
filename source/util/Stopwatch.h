#pragma once

#include <chrono>
#include <string>

namespace game
{
    // Stopwatch for the per-drill and whole-run timers. Time only advances while
    // running, so it can be paused and resumed. Wall-clock (steady_clock) by
    // default; see SetSimulationTime for the deterministic mode the course uses.
    class Stopwatch
    {
    public:
        void Reset();          // stop and zero the accumulated time
        void Start();          // start, or resume after Stop()
        void Stop();           // freeze; accumulated time is kept

        bool IsRunning() const { return m_running; }
        double ElapsedSeconds() const;

        // Simulation-time mode: the stopwatch ignores the wall clock and only
        // advances through Advance(), i.e. by the simulated time of the ticks
        // that ran while it was running. Run and drill times then depend on
        // the simulation alone - a replay re-simulated at 50x speed reports the
        // same time, and a hitch or alt-tab can't add time to a score.
        void SetSimulationTime(bool enabled) { m_simulationTime = enabled; }
        bool UsesSimulationTime() const { return m_simulationTime; }
        void Advance(double seconds);

    private:
        using Clock = std::chrono::steady_clock;

        bool m_simulationTime = false;
        bool m_running = false;
        Clock::time_point m_startPoint{};
        double m_accumulatedSeconds = 0.0;
    };

    // Formats a duration as "MM:SS.cs" with two-digit centiseconds, e.g.
    // 62.371 -> "01:02.37". Negative inputs clamp to "00:00.00".
    std::string FormatStopwatch(double seconds);
}
