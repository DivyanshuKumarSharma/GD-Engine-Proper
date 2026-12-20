#pragma once
#include <array>
#include <cstdint>
#include <glm/vec2.hpp>
#include <string>
#include <unordered_map>
#include <vector>

namespace eng
{
    class InputManager
    {
    public:
        enum class BindingType
        {
            Keyboard,
            MouseButton,
            MouseWheel   // code +1 = wheel up, -1 = wheel down; "pressed" for one frame per notch
        };

        struct ActionBinding
        {
            BindingType type = BindingType::Keyboard;
            int code = -1;
        };

        // Everything gameplay reads from input during one simulation tick,
        // expressed in actions rather than keys: bit i refers to actionTable[i].
        // Binding-independent, so a recorded frame replays the same way on a
        // machine with different key bindings. Used for deterministic replays,
        // headless verification and input bots.
        static constexpr std::size_t kMaxFrameActions = 32;
        struct ActionFrame
        {
            std::uint32_t down = 0;
            std::uint32_t pressed = 0;
            std::uint32_t released = 0;
            float lookX = 0.0f;   // mouse movement this tick, in pixels
            float lookY = 0.0f;
            float scroll = 0.0f;

            bool operator==(const ActionFrame& o) const
            {
                return down == o.down && pressed == o.pressed && released == o.released &&
                       lookX == o.lookX && lookY == o.lookY && scroll == o.scroll;
            }
            bool operator!=(const ActionFrame& o) const { return !(*this == o); }
        };

    private:
        InputManager() = default;
        InputManager(const InputManager&) = delete;
        InputManager(InputManager&&) = delete;
        InputManager& operator=(const InputManager&) = delete;
        InputManager& operator=(InputManager&&) = delete;

    public:
        void SetKeyPressed(int key, bool pressed);
        bool IsKeyPressed(int key) const;
        bool WasKeyPressed(int key) const;
        bool WasKeyReleased(int key) const;

        void SetMouseButtonPressed(int button, bool pressed);
        bool IsMouseButtonPressed(int button) const;

        void SetMouseButtonWasPressed(int button, bool pressed);
        bool WasMouseButtonPressed(int button) const;

        void SetMouseButtonWasReleased(int button, bool pressed);
        bool WasMouseButtonReleased(int button) const;

        void SetMousePositionOld(const glm::vec2& pos);
        const glm::vec2& GetMousePositionOld() const;

        void SetMousePositionCurrent(const glm::vec2& pos);
        const glm::vec2& GetMousePositionCurrent() const;

        void SetMousePositionChanged(bool changed);
        bool IsMousePositionChanged() const;

        // Accumulates scroll this frame (positive = up). Cleared by ClearStates.
        void AddScroll(float delta);
        float GetScrollDelta() const;

        // While suppressed, every query below reports "not pressed" and the mouse
        // is reported as not moved. The editor sets this so panel interaction and
        // the free-fly camera never reach gameplay input.
        void SetSuppressed(bool suppressed) { m_suppressed = suppressed; }
        bool IsSuppressed() const { return m_suppressed; }

        bool LoadActionMap(const std::string& jsonText, std::string* errorMessage = nullptr);
        void ClearActionMap();
        bool HasAction(const std::string& action) const;
        bool IsActionDown(const std::string& action) const;
        bool WasActionPressed(const std::string& action) const;
        bool WasActionReleased(const std::string& action) const;

        // Clears this tick's edges (pressed/released/scroll) and makes the
        // current mouse position the baseline for the next delta.
        void ClearStates();

        // ---- Action frames (record / replay / bots) ----
        // Sorted names of every action in the loaded map (a stable table).
        std::vector<std::string> GetActionNames() const;
        // Snapshot of the live device state, as actions. Actions beyond
        // kMaxFrameActions are ignored (LoadActionMap callers can check).
        ActionFrame CaptureFrame(const std::vector<std::string>& actionTable) const;
        // While a frame is injected, every action/mouse/scroll query answers
        // from it instead of the devices; raw key/mouse-button queries report
        // nothing pressed, so device input cannot leak into a replay.
        void InjectFrame(const std::vector<std::string>& actionTable, const ActionFrame& frame);
        void ClearInjectedFrame();
        bool IsInjecting() const { return m_injecting; }

    private:
        bool WheelNotch(int upCode) const;
        int InjectedBit(const std::string& action) const;

        std::array<bool, 512> m_keys = { false };
        std::array<bool, 512> m_keyPressed = { false };
        std::array<bool, 512> m_keyReleased = { false };
        std::array<bool, 16> m_mouseKeys = { false };
        std::array<bool, 16> m_mouseKeyPressed = { false };
        std::array<bool, 16> m_mouseKeyReleased = { false };
        std::unordered_map<std::string, std::vector<ActionBinding>> m_actions;
        bool m_suppressed = false;
        glm::vec2 m_mousePositionOld = glm::vec2(0.0f);
        glm::vec2 m_mousePositionCurrent = glm::vec2(0.0f);
        bool m_mousePositionChanged = false;
        float m_scrollDelta = 0.0f;

        bool m_injecting = false;
        ActionFrame m_injected;
        std::unordered_map<std::string, int> m_injectedIndex;
        glm::vec2 m_injectedOld = glm::vec2(0.0f);
        glm::vec2 m_injectedCurrent = glm::vec2(0.0f);

        friend class Engine;
    };
}
