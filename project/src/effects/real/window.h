#pragma once
#include "effects/real/com.h"
#include "infrastructure/bounded_vector.h"
#include "interior/monitors.h"
#include "interior/presets.h"

#include <optional>

namespace real {

struct WindowSettings
{
    bool topmost;
    bool clickThrough;
    bool excludeFromCapture;
    bool redirectionBitmap;
};

struct OutputWindow
{
    UniqueWindow handle;
};

using PresetHotkeyEvents = infra::BoundedVector<interior::PresetSlot, 16>;

struct WindowEvents
{
    bool quit;
    PresetHotkeyEvents presetHotkeys;
};

constexpr int kHotkeyPresetBase = 100;

// Registers a window class, treating "already registered" as success. Shared with the control panel.
[[nodiscard]] infra::Status<Error> RegisterWindowClass(const WNDCLASSEXW& description) noexcept;

// The icon the executable carries, at the two sizes a window class is asked for. Shared with the resource
// it comes from, so neither is freed; nothing at all when the executable carries none, and a class given
// nothing shows the system's default.
[[nodiscard]] HICON LargeAppIcon() noexcept;
[[nodiscard]] HICON SmallAppIcon() noexcept;
// Starts this program again with different arguments and leaves it running; used when the operator asks
// the panel for a session the current one cannot become.
[[nodiscard]] infra::Status<Error> StartProcess(std::wstring_view executable, std::wstring_view arguments) noexcept;

[[nodiscard]] infra::Status<Error> SetDpiAwareness() noexcept;
[[nodiscard]] infra::Result<interior::MonitorList, Error> EnumerateMonitors() noexcept;
// The first visible top-level window whose title contains what was asked for, as a source of its own.
[[nodiscard]] infra::Result<interior::MonitorInfo, Error> FindWindowNamed(const interior::WindowTitle& asked) noexcept;
// The title of a window, for showing which one was picked. Empty once the window has gone.
[[nodiscard]] interior::WindowTitle TitleOfWindow(interior::MonitorHandle window) noexcept;
// The top-level window under a point on the screen, skipping this program's own windows. Nothing over the
// desktop, or over anything of ours.
[[nodiscard]] std::optional<interior::MonitorHandle> WindowUnder(long x, long y) noexcept;
// Where that window is now, so the overlay can follow it. Nothing once the window has gone.
[[nodiscard]] std::optional<interior::ScreenRect> BoundsOfWindow(interior::MonitorHandle window) noexcept;

// Whether a window is still something to capture. Closed, hidden and minimised all answer no, and a
// session following such a window is built again for the monitor its source names.
[[nodiscard]] bool IsWindowShowing(interior::MonitorHandle window) noexcept;
// Moves the overlay so its top-left sits where the given point is. Its size is the session's and stays.
void MoveOutputWindow(const OutputWindow& window, const interior::ScreenRect& rect) noexcept;

// Moves the overlay and puts it directly above `above` in the stack, so a window raised in front of the
// one being worked on covers the overlay too rather than being hidden behind a picture of what it covers.
void MoveOutputWindowAbove(const OutputWindow& window, const interior::ScreenRect& rect, HWND above) noexcept;

// Whether the overlay is already where that call would put it. Asked of the stack each time the window
// being followed is looked at, because being raised over the overlay is what makes the effect vanish.
[[nodiscard]] bool IsOutputWindowPlaced(const OutputWindow& window, const interior::ScreenRect& rect, HWND above) noexcept;

// Puts the overlay directly behind one of our own windows, and asks whether it is there already. The
// overlay covers a whole monitor, so the panel has to be in front of it or it cannot be seen at all.
[[nodiscard]] bool IsOutputWindowBehind(const OutputWindow& window, HWND front) noexcept;
void KeepOutputWindowBehind(const OutputWindow& window, HWND front) noexcept;

// Whether a window has the style that keeps it above every window without it.
[[nodiscard]] bool IsTopmostWindow(HWND window) noexcept;

// Puts the overlay back above everything, for after it was kept behind a window that is not.
void RaiseOutputWindow(const OutputWindow& window) noexcept;

// Puts a window back into every capture on the machine, for when our own capture excludes it by name.
[[nodiscard]] infra::Status<Error> UncoverWindow(HWND window) noexcept;
[[nodiscard]] infra::Result<OutputWindow, Error> CreateOutputWindow(const interior::ScreenRect& rect, const WindowSettings& settings) noexcept;
// Registers bare F1 through F12 (MOD_NOREPEAT) for every slot with a saved preset, and unregisters cleared
// slots so unassigned keys pass through to other programs. A key held by Windows or another program is marked Busy.
[[nodiscard]] interior::PresetKeyStates SyncPresetHotkeys(const OutputWindow& window, const interior::PresetAssignedMask& assigned, const interior::PresetKeyStates& previous) noexcept;
void ShowOutputWindow(const OutputWindow& window) noexcept;
[[nodiscard]] infra::Result<WindowEvents, Error> PumpEvents(const OutputWindow& window) noexcept;

// Changes how the output window behaves: whether the capture sees it, whether it stays above everything,
// and whether the mouse passes through it. The redirection surface is fixed when the window is made.
[[nodiscard]] infra::Status<Error> ApplyWindowSettings(const OutputWindow& window, const WindowSettings& settings) noexcept;

} // namespace real
