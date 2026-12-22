#pragma once

#include "azipod_model.hpp"

#include <windows.h>
#include <commctrl.h>

#include <string>
#include <vector>

namespace azp_ui {

enum CtrlId {
    ID_TAB = 100,
    ID_BTN_CALM = 201,
    ID_BTN_CURRENT,
    ID_BTN_ICE,
    ID_BTN_BURST10,
    ID_BTN_SAVE_VESSEL,
    ID_BTN_SEND_SHORE,
    ID_BTN_ANALYZE,
    ID_BTN_LOAD_NB512,
    ID_BTN_SCALE_100,
    ID_BTN_SCALE_115,
    ID_BTN_SCALE_125,
    ID_BTN_SCALE_150,
    ID_BTN_FIT_SCREEN,

    ID_BTN_SENSOR_BASE = 300,

    ID_BTN_PARAM_RPM = 320,
    ID_BTN_PARAM_ANGLE,
    ID_BTN_PARAM_OIL_TEMP,
    ID_BTN_PARAM_IRON,
    ID_BTN_PARAM_WATER,
    ID_BTN_PARAM_VIBRO,

    ID_BTN_PLOT_TIME = 400,
    ID_BTN_PLOT_VEL,
    ID_BTN_PLOT_ACC,
    ID_BTN_PLOT_ENV,
    ID_BTN_PLOT_RUL,

    ID_BTN_OPEN_VESSEL = 500,
    ID_BTN_OPEN_SHORE,
    ID_BTN_REFRESH_FILES,
    ID_LIST_FILES,

    ID_EDIT_MONITOR = 600,
    ID_EDIT_SENSORS,
    ID_EDIT_HELP,
    ID_CANVAS_THRUSTERS = 700,
    ID_CANVAS_PLOT = 701,

    ID_TIMER_BURST = 900
};

enum PlotMode {
    PLOT_TIME = 0,
    PLOT_VEL,
    PLOT_ACC,
    PLOT_ENV,
    PLOT_RUL
};

inline constexpr COLORREF CLR_BG     = RGB(243, 246, 250);
inline constexpr COLORREF CLR_CARD   = RGB(255, 255, 255);
inline constexpr COLORREF CLR_BORDER = RGB(214, 222, 232);
inline constexpr COLORREF CLR_NAVY   = RGB(29, 78, 137);
inline constexpr COLORREF CLR_TEXT   = RGB(22, 32, 44);
inline constexpr COLORREF CLR_MUTED  = RGB(95, 109, 126);
inline constexpr COLORREF CLR_ZONE_A = RGB(22, 163, 74);
inline constexpr COLORREF CLR_ZONE_B = RGB(202, 138, 4);
inline constexpr COLORREF CLR_ZONE_C = RGB(234, 88, 12);
inline constexpr COLORREF CLR_ZONE_D = RGB(220, 38, 38);

struct UiCtx {
    azp::AppState state;
    HWND hwnd = nullptr;
    HWND hTab = nullptr;
    HWND hStatus = nullptr;
    HWND hEditMonitor = nullptr;
    HWND hEditSensors = nullptr;
    HWND hEditHelp = nullptr;
    HWND hListFiles = nullptr;
    HWND hCanvasThrusters = nullptr;
    HWND hCanvasPlot = nullptr;

    std::vector<HWND> topBtns;
    std::vector<HWND> tab0Ctrls;
    std::vector<HWND> tab1Ctrls;
    std::vector<HWND> tab2Ctrls;
    std::vector<HWND> tab3Ctrls;
    std::vector<HWND> tab4Ctrls;
    std::vector<HWND> tab5Ctrls;

    HBRUSH brBg = nullptr;
    HBRUSH brCard = nullptr;
    HFONT fUi = nullptr;
    HFONT fBold = nullptr;
    HFONT fMono = nullptr;

    double scale = 1.0;
    int activeTab = 0;
    PlotMode plotMode = PLOT_VEL;
    int selectedParam = 0;
    int nb512Cursor = 0;

    bool burstRunning = false;
    int burstStep = 0;
    std::vector<azp::BurstSample> burstBuf;
    // Runtime GDI+ state & animation
    double animPhase = 0.0;
    ULONG_PTR gdiplusToken = 0;
    int openDropdown = 0; // 0=none, 1=sea, 2=measure, 3=sensor, 4=resolution, 5=faults
    int resPreset = 0;    // 0=1280x720, 1=1366x768, 2=1600x900, 3=1920x1080, 4=fullscreen
    int draggingPod = 0;  // 0=none, 1=PORT, 2=STBD
    bool splashActive = true;
    int splashTick = 0;
    float portCx = 0, portCy = 0, portRad = 60;
    float stbdCx = 0, stbdCy = 0, stbdRad = 60;
    // Real-time plots + zoom/pan
    bool livePlots = true;
    double livePhase = 0.0;
    double plotZoomX = 1.0;
    double plotPanX = 0.0;
    bool plotDragging = false;
    POINT plotDragStart{};
    double plotPanStartX = 0.0;
    RECT plotRect{};
};

extern UiCtx g_ui;
extern const wchar_t* const kHelpText;

std::wstring u8w(const std::string& s);
std::wstring fmt_d(double v, int prec = 2);
COLORREF zone_color(const std::string& z);

void update_status_bar();
void refresh_monitor_text();
void refresh_sensors_text();
void refresh_files_list();
void refresh_all_views();
void show_tab(int idx);
void draw_thrusters_canvas(HDC hdc, const RECT& rc);
void draw_plot_canvas(HDC hdc, const RECT& rc);

} // namespace azp_ui
