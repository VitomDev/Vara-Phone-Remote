#pragma once

#include <windows.h>

namespace vara {

enum class LaserMode { Off, Dot, Spot };

// The presentation pointer: a red dot, or a spotlight that dims everything
// else on the screen. Both float above every window and let clicks through.
// It moves on its own, so the mouse cursor stays where it was.
class LaserOverlay {
public:
    LaserOverlay() = default;
    ~LaserOverlay();
    LaserOverlay(const LaserOverlay&) = delete;
    LaserOverlay& operator=(const LaserOverlay&) = delete;

    bool Create(HINSTANCE instance);
    void SetMode(LaserMode mode);
    LaserMode Mode() const { return mode_; }
    // Physical pixels, as the phone turns; kept on a monitor.
    void MoveBy(double dx, double dy);
    // The middle of the monitor it is on.
    void Center();
    void MoveTo(POINT point);
    POINT Position() const { return {static_cast<LONG>(x_), static_cast<LONG>(y_)}; }
    // Topmost windows that open later (a slide show) would cover it.
    void KeepOnTop();

private:
    void Place();
    void DrawDot();

    HINSTANCE instance_ = nullptr;
    HWND dot_ = nullptr;
    HWND spot_ = nullptr;
    LaserMode mode_ = LaserMode::Off;
    double x_ = 0;
    double y_ = 0;
    int dotSize_ = 0;
    RECT spotMonitor_{};
};

}  // namespace vara
