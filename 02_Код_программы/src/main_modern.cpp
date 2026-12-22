#include "ui_state.hpp"
#include "ui_theme.hpp"

#include <shellapi.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace azp_ui {

UiCtx g_ui;

static const int ID_TIMER_ANIM = 901;
static const int ID_DD_SEA     = 801;
static const int ID_DD_MEASURE = 802;
static const int ID_DD_SENSOR  = 803;
static const int ID_DD_RES     = 804;
static const int ID_DD_FAULT   = 805;
static const int ID_RES_BASE   = 820; // 820..824
static const int ID_FAULT_BASE = 840; // 840..850
static const int ID_PLOT_LIVE  = 830;
static const int ID_PLOT_ZOUT  = 831;
static const int ID_PLOT_ZIN   = 832;
static const int ID_PLOT_ZRES  = 833;

static std::vector<HitBtn> g_hits;
static std::vector<HitBtn> g_dd_hits;
static RECT g_dd_anchor_sea{}, g_dd_anchor_meas{}, g_dd_anchor_sens{}, g_dd_anchor_res{}, g_dd_anchor_fault{};
static int g_hover_id = 0;

static const std::vector<std::pair<std::string, std::wstring>>& fault_menu_items() {
    static const std::vector<std::pair<std::string, std::wstring>> items = {
        {"normal",           L"Штатная работа (Норма)"},
        {"bearing",          L"Дефект подшипника гондолы (BPFO/BPFI)"},
        {"imbalance",        L"Дисбаланс ротора / гребного винта (1X)"},
        {"misalignment",     L"Расцентровка валопровода / муфты (2X)"},
        {"cavitation",       L"Кавитация лопастей винта (ВЧ-шум)"},
        {"looseness",        L"Ослабление фундамента / люфт опоры"},
        {"electromagnetic_2f", L"Электромагнитная асимметрия (2f = 100 Гц)"},
        {"cylinder_misfire", L"Пропуск вспышки / перекос ГД (ГЭС)"}
    };
    return items;
}

static void apply_resolution(HWND hwnd, int preset) {
    g_ui.resPreset = preset;
    static const int kW[4] = {1280, 1366, 1600, 1920};
    static const int kH[4] = {720,  768,  900,  1080};
    static const double kS[4] = {0.96, 1.0, 1.15, 1.32};
    if (preset == 4) {
        ShowWindow(hwnd, SW_MAXIMIZE);
        RECT cr; GetClientRect(hwnd, &cr);
        int cw = cr.right - cr.left;
        g_ui.scale = std::clamp(cw / 1366.0, 0.92, 1.45);
    } else if (preset >= 0 && preset < 4) {
        ShowWindow(hwnd, SW_RESTORE);
        g_ui.scale = kS[preset];
        RECT wr{0, 0, kW[preset], kH[preset]};
        AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
        int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
        int sx = (GetSystemMetrics(SM_CXSCREEN) - ww) / 2;
        int sy = std::max(0, (GetSystemMetrics(SM_CYSCREEN) - wh) / 2);
        SetWindowPos(hwnd, nullptr, sx, sy, ww, wh, SWP_NOZORDER);
    }
    g_ui.state.status_line = "Разрешение окна обновлено.";
}

static void handle_command(HWND hwnd, int id) {
    if (id == ID_DD_SEA)     { g_ui.openDropdown = (g_ui.openDropdown == 1) ? 0 : 1; InvalidateRect(hwnd, nullptr, FALSE); return; }
    if (id == ID_DD_MEASURE) { g_ui.openDropdown = (g_ui.openDropdown == 2) ? 0 : 2; InvalidateRect(hwnd, nullptr, FALSE); return; }
    if (id == ID_DD_SENSOR)  { g_ui.openDropdown = (g_ui.openDropdown == 3) ? 0 : 3; InvalidateRect(hwnd, nullptr, FALSE); return; }
    if (id == ID_DD_RES)     { g_ui.openDropdown = (g_ui.openDropdown == 4) ? 0 : 4; InvalidateRect(hwnd, nullptr, FALSE); return; }
    if (id == ID_DD_FAULT)   { g_ui.openDropdown = (g_ui.openDropdown == 5) ? 0 : 5; InvalidateRect(hwnd, nullptr, FALSE); return; }
    g_ui.openDropdown = 0;

    if (id == ID_BTN_CALM) { g_ui.state.simulate_sea(azp::SeaCondition::CalmWater); }
    else if (id == ID_BTN_CURRENT) { g_ui.state.simulate_sea(azp::SeaCondition::AgainstCurrent); }
    else if (id == ID_BTN_ICE) { g_ui.state.simulate_sea(azp::SeaCondition::Ice); }
    else if (id == ID_BTN_BURST10 && !g_ui.burstRunning) {
        g_ui.burstRunning = true; g_ui.burstStep = 0; g_ui.burstBuf.clear();
        SetTimer(hwnd, ID_TIMER_BURST, 1000, nullptr);
    } else if (id == ID_BTN_SAVE_VESSEL) {
        std::string err; auto p = g_ui.state.save_current_to_vessel(&err);
        if (!p.empty()) MessageBoxW(hwnd, (L"Сохранено на судне:\n" + p.wstring()).c_str(), L"Архив судна", MB_OK | MB_ICONINFORMATION);
    } else if (id == ID_BTN_SEND_SHORE) {
        std::string err; auto p = g_ui.state.export_vessel_to_shore(&err);
        if (!p.empty()) MessageBoxW(hwnd, (L"Пакет для берега сформирован:\n" + p.wstring() + L"\n\nВнутри: замеры, shore_summary.csv, manifest.json, shore_report.html").c_str(), L"Отправка на берег", MB_OK | MB_ICONINFORMATION);
    } else if (id == ID_BTN_ANALYZE) {
        g_ui.state.run_diagnostics(); g_ui.state.run_forecast_and_analysis();
        MessageBoxW(hwnd, u8w(g_ui.state.build_analysis_report_text()).c_str(), L"Анализ и прогноз (RUL)", MB_OK | MB_ICONINFORMATION);
    } else if (id == ID_BTN_LOAD_NB512) {
        if (!g_ui.state.nb512_entries.empty()) g_ui.state.load_nb512_entry(static_cast<std::size_t>(g_ui.nb512Cursor++ % g_ui.state.nb512_entries.size()));
        else MessageBoxW(hwnd, L"Файл data\\nb512_procheck.svgb не найден.", L"NB 512", MB_OK | MB_ICONWARNING);
    } else if (id >= ID_BTN_SENSOR_BASE && id < ID_BTN_SENSOR_BASE + 9) {
        g_ui.state.active_sensor = svg::kSensorKeys[id - ID_BTN_SENSOR_BASE];
    } else if (id >= ID_BTN_PLOT_TIME && id <= ID_BTN_PLOT_RUL) {
        g_ui.plotMode = static_cast<PlotMode>(id - ID_BTN_PLOT_TIME);
    } else if (id == ID_BTN_OPEN_VESSEL) {
        ShellExecuteW(hwnd, L"open", g_ui.state.vessel_dir.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else if (id == ID_BTN_OPEN_SHORE) {
        ShellExecuteW(hwnd, L"open", g_ui.state.shore_dir.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else if (id == ID_BTN_REFRESH_FILES) {
        g_ui.state.refresh_file_list();
    } else if (id >= 1000 && id < 1006) {
        g_ui.activeTab = id - 1000;
    } else if (id >= ID_RES_BASE && id <= ID_RES_BASE + 4) {
        apply_resolution(hwnd, id - ID_RES_BASE);
    } else if (id == ID_PLOT_LIVE) {
        g_ui.livePlots = !g_ui.livePlots;
        g_ui.state.status_line = g_ui.livePlots ? "Live-графики включены." : "Live-графики на паузе.";
    } else if (id == ID_PLOT_ZOUT) {
        g_ui.plotZoomX = std::clamp(g_ui.plotZoomX / 1.5, 0.25, 25.0);
    } else if (id == ID_PLOT_ZIN) {
        g_ui.plotZoomX = std::clamp(g_ui.plotZoomX * 1.5, 0.25, 25.0);
    } else if (id == ID_PLOT_ZRES) {
        g_ui.plotZoomX = 1.0;
        g_ui.plotPanX = 0.0;
    } else if (id >= ID_FAULT_BASE && id < ID_FAULT_BASE + static_cast<int>(fault_menu_items().size())) {
        const auto& fitem = fault_menu_items()[static_cast<std::size_t>(id - ID_FAULT_BASE)];
        g_ui.state.inject_fault(fitem.first, true);
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

static void add_btn(Gdiplus::Graphics& g, float x, float y, float w, float h, int id, const std::wstring& lbl,
                    bool active, bool dark_bar, float scale, bool accent = false) {
    using namespace Gdiplus;
    RECT r{static_cast<LONG>(x), static_cast<LONG>(y), static_cast<LONG>(x + w), static_cast<LONG>(y + h)};
    g_hits.push_back({r, id, active, lbl, accent, false});
    bool hover = (g_hover_id == id);

    Color bg, fg, bd;
    if (dark_bar) {
        bg = accent ? pal::Accent : (active ? Color(255, 255, 255) : (hover ? Color(48, 86, 128) : Color(30, 62, 98)));
        fg = active ? pal::HeaderDark : Color(241, 245, 249);
        bd = accent ? pal::Accent : (active ? Color(255, 255, 255) : Color(55, 96, 140));
    } else {
        bg = active ? pal::Accent : (hover ? pal::AccentSoft : pal::Surface);
        fg = active ? Color(255, 255, 255) : (hover ? pal::Accent : pal::Text);
        bd = active ? pal::Accent : pal::BorderStrong;
    }
    fill_round_rect(g, x, y, w, h, 7.0f * scale, bg, &bd, 1.0f);
    Font f(L"Segoe UI", 11.0f * scale, active || accent ? FontStyleBold : FontStyleRegular, UnitPixel);
    draw_text(g, lbl, f, RectF(x, y, w, h), fg, StringAlignmentCenter, StringAlignmentCenter);
}

static void draw_dropdown_menu(Gdiplus::Graphics& g, const RECT& anchor,
                               const std::vector<std::pair<int, std::wstring>>& items,
                               int active_id, float sc) {
    using namespace Gdiplus;
    if (items.empty()) return;
    REAL mw = std::max<REAL>(static_cast<REAL>(anchor.right - anchor.left), 220.0f * sc);
    REAL ih = 30.0f * sc;
    REAL mh = static_cast<REAL>(items.size()) * ih + 8.0f * sc;
    REAL mx = static_cast<REAL>(anchor.left);
    if (mx + mw > 1900.0f) mx = static_cast<REAL>(anchor.right) - mw;
    REAL my = static_cast<REAL>(anchor.bottom) + 4.0f * sc;

    // Shadow & card
    fill_round_rect(g, mx + 2, my + 4, mw, mh, 9.0f * sc, Color(38, 15, 23, 42), nullptr);
    fill_round_rect(g, mx, my, mw, mh, 9.0f * sc, pal::Surface, &pal::BorderStrong, 1.2f);
    Font f(L"Segoe UI", 11.5f * sc, FontStyleRegular, UnitPixel);
    Font fB(L"Segoe UI", 11.5f * sc, FontStyleBold, UnitPixel);

    for (std::size_t i = 0; i < items.size(); ++i) {
        REAL iy = my + 4.0f * sc + static_cast<REAL>(i) * ih;
        RECT ir{static_cast<LONG>(mx + 4 * sc), static_cast<LONG>(iy),
                static_cast<LONG>(mx + mw - 4 * sc), static_cast<LONG>(iy + ih)};
        g_dd_hits.push_back({ir, items[i].first, items[i].first == active_id, items[i].second, false, false});
        bool hov = (g_hover_id == items[i].first);
        bool act = (items[i].first == active_id);
        if (act || hov) {
            fill_round_rect(g, static_cast<REAL>(ir.left), static_cast<REAL>(ir.top + 1),
                            static_cast<REAL>(ir.right - ir.left), static_cast<REAL>(ir.bottom - ir.top - 2),
                            6.0f * sc, act ? pal::AccentSoft : pal::SurfaceAlt, nullptr);
        }
        draw_text(g, (act ? L"✓  " : L"    ") + items[i].second, act ? fB : f,
                  RectF(static_cast<REAL>(ir.left + 6 * sc), static_cast<REAL>(ir.top),
                        static_cast<REAL>(ir.right - ir.left - 12 * sc), ih),
                  act ? pal::Accent : pal::Text);
    }
}

static void paint_app(HWND hwnd, HDC hdc) {
    using namespace Gdiplus;
    RECT cr; GetClientRect(hwnd, &cr);
    int w = cr.right - cr.left, h = cr.bottom - cr.top;
    if (w <= 0 || h <= 0) return;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
    HBITMAP oldBmp = static_cast<HBITMAP>(SelectObject(memDC, memBmp));

    Graphics g(memDC);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    g_hits.clear();
    g_dd_hits.clear();
    float sc = static_cast<float>(g_ui.scale);

    SolidBrush bgBr(pal::Bg);
    g.FillRectangle(&bgBr, 0, 0, w, h);

    REAL hdr_h = 58.0f * sc;
    LinearGradientBrush hdrBr(PointF(0, 0), PointF(static_cast<REAL>(w), 0), pal::HeaderDark, pal::HeaderMid);
    g.FillRectangle(&hdrBr, 0.0f, 0.0f, static_cast<REAL>(w), hdr_h);
    Font fBrand(L"Segoe UI", 17.0f * sc, FontStyleBold, UnitPixel);
    Font fSub(L"Segoe UI", 10.5f * sc, FontStyleRegular, UnitPixel);
    draw_text(g, L"⚓  ПК «Азипод-Диагностика»", fBrand, RectF(16 * sc, 8 * sc, 240 * sc, 24 * sc), Color(255, 255, 255));
    draw_text(g, L"Система контроля ВРК (РМРС / ISO 10816-3)", fSub, RectF(18 * sc, 33 * sc, 245 * sc, 18 * sc), Color(186, 230, 253));

    // Compact grouped dropdown triggers in header
    REAL bh = 32.0f * sc, by = (hdr_h - bh) * 0.5f, bx = 266.0f * sc;
    std::wstring seaLbl = L"Вода: " + u8w(azp::sea_condition_label(g_ui.state.sea)) + L" ▾";
    g_dd_anchor_sea = {static_cast<LONG>(bx), static_cast<LONG>(by), static_cast<LONG>(bx + 168 * sc), static_cast<LONG>(by + bh)};
    add_btn(g, bx, by, 168 * sc, bh, ID_DD_SEA, seaLbl, g_ui.openDropdown == 1, true, sc); bx += 174 * sc;

    g_dd_anchor_fault = {static_cast<LONG>(bx), static_cast<LONG>(by), static_cast<LONG>(bx + 132 * sc), static_cast<LONG>(by + bh)};
    add_btn(g, bx, by, 132 * sc, bh, ID_DD_FAULT, g_ui.state.active_fault == "normal" ? L"Поломка: Нет ▾" : L"Поломка: ВКЛ ▾",
            g_ui.openDropdown == 5 || g_ui.state.active_fault != "normal", true, sc); bx += 138 * sc;

    std::wstring measLbl = g_ui.burstRunning
        ? (L"Замер " + std::to_wstring(g_ui.burstStep) + L"/10 ▾")
        : L"Замеры и экспорт ▾";
    g_dd_anchor_meas = {static_cast<LONG>(bx), static_cast<LONG>(by), static_cast<LONG>(bx + 148 * sc), static_cast<LONG>(by + bh)};
    add_btn(g, bx, by, 148 * sc, bh, ID_DD_MEASURE, measLbl, g_ui.openDropdown == 2, true, sc, true); bx += 154 * sc;

    int sidx = 1;
    for (int i = 0; i < 9; ++i) if (g_ui.state.active_sensor == svg::kSensorKeys[i]) sidx = i + 1;
    std::wstring sensLbl = L"Датчик: Д" + std::to_wstring(sidx) + L" ▾";
    g_dd_anchor_sens = {static_cast<LONG>(bx), static_cast<LONG>(by), static_cast<LONG>(bx + 114 * sc), static_cast<LONG>(by + bh)};
    add_btn(g, bx, by, 114 * sc, bh, ID_DD_SENSOR, sensLbl, g_ui.openDropdown == 3, true, sc); bx += 120 * sc;

    add_btn(g, bx, by, 92 * sc, bh, ID_BTN_ANALYZE, L"Анализ RUL", false, true, sc); bx += 98 * sc;
    add_btn(g, bx, by, 68 * sc, bh, ID_BTN_LOAD_NB512, L"NB 512", false, true, sc);

    // Right-aligned game-style resolution selector
    static const wchar_t* kResShort[5] = {L"1280×720", L"1366×768", L"1600×900", L"1920×1080", L"Полный экран"};
    REAL resW = 148.0f * sc;
    REAL rx = static_cast<REAL>(w) - 16 * sc - resW;
    g_dd_anchor_res = {static_cast<LONG>(rx), static_cast<LONG>(by), static_cast<LONG>(rx + resW), static_cast<LONG>(by + bh)};
    add_btn(g, rx, by, resW, bh, ID_DD_RES, std::wstring(L"Экран: ") + kResShort[std::clamp(g_ui.resPreset, 0, 4)] + L" ▾",
            g_ui.openDropdown == 4, true, sc);

    REAL ty = hdr_h + 10 * sc, th = 32 * sc, tx = 16 * sc;
    const wchar_t* tabs[6] = {L"Мониторинг", L"Датчики", L"Движители", L"Графики (Спектры)", L"Файлы", L"Инструкция"};
    REAL tw[6] = {112, 92, 102, 146, 82, 108};
    for (int i = 0; i < 6; ++i) {
        add_btn(g, tx, ty, tw[i] * sc, th, 1000 + i, tabs[i], g_ui.activeTab == i, false, sc);
        tx += (tw[i] + 8) * sc;
    }

    REAL pad = 16 * sc, cy = ty + th + 12 * sc, status_h = 26 * sc;
    REAL ch = static_cast<REAL>(h) - cy - status_h - 6 * sc;

    if (g_ui.activeTab == 3) {
        REAL sx = pad;
        const wchar_t* ml[5] = {L"Временной сигнал", L"БПФ Скорость", L"БПФ Ускорение", L"Огибающая Гильберта", L"Тренд RUL"};
        REAL mw[5] = {138, 120, 126, 160, 102};
        for (int i = 0; i < 5; ++i) {
            add_btn(g, sx, cy, mw[i] * sc, 28 * sc, ID_BTN_PLOT_TIME + i, ml[i], g_ui.plotMode == i, false, sc);
            sx += (mw[i] + 8) * sc;
        }
        sx += 14 * sc;
        add_btn(g, sx, cy, 108 * sc, 28 * sc, ID_PLOT_LIVE, g_ui.livePlots ? L"Live: ВКЛ" : L"Live: ПАУЗА", g_ui.livePlots, false, sc); sx += 114 * sc;
        add_btn(g, sx, cy, 34 * sc, 28 * sc, ID_PLOT_ZOUT, L"−", false, false, sc); sx += 38 * sc;
        add_btn(g, sx, cy, 34 * sc, 28 * sc, ID_PLOT_ZIN, L"+", false, false, sc); sx += 38 * sc;
        add_btn(g, sx, cy, 70 * sc, 28 * sc, ID_PLOT_ZRES, L"Сброс", false, false, sc);
        cy += 36 * sc; ch -= 36 * sc;
    } else if (g_ui.activeTab == 4) {
        add_btn(g, pad, cy, 170 * sc, 28 * sc, ID_BTN_OPEN_VESSEL, L"Открыть архив судна", false, false, sc);
        add_btn(g, pad + 178 * sc, cy, 180 * sc, 28 * sc, ID_BTN_OPEN_SHORE, L"Открыть экспорт берега", false, false, sc);
        add_btn(g, pad + 366 * sc, cy, 100 * sc, 28 * sc, ID_BTN_REFRESH_FILES, L"Обновить", false, false, sc);
        cy += 36 * sc; ch -= 36 * sc;
    }

    RectF body(pad, cy, static_cast<REAL>(w) - 2 * pad, std::max(80.0f, ch));
    switch (g_ui.activeTab) {
        case 0: render_monitoring_tab(g, body, sc, g_ui.animPhase); break;
        case 1: render_sensors_tab(g, body, sc, g_ui.animPhase); break;
        case 2: render_thrusters_tab(g, body, sc, g_ui.animPhase); break;
        case 3: render_plots_tab(g, body, sc); break;
        case 4: render_files_tab(g, body, sc); break;
        case 5: render_help_tab(g, body, sc); break;
    }

    SolidBrush stBg(pal::Surface);
    g.FillRectangle(&stBg, 0.0f, static_cast<REAL>(h) - status_h, static_cast<REAL>(w), status_h);
    Pen stLn(pal::Border, 1.0f);
    g.DrawLine(&stLn, 0.0f, static_cast<REAL>(h) - status_h, static_cast<REAL>(w), static_cast<REAL>(h) - status_h);
    std::wstring stTxt = g_ui.burstRunning
        ? (L"● Выполняется 10-секундный замер: отсчёт " + std::to_wstring(g_ui.burstStep) + L" / 10...")
        : (L"●  " + u8w(g_ui.state.status_line));
    draw_text(g, stTxt, fSub, RectF(16 * sc, static_cast<REAL>(h) - status_h, static_cast<REAL>(w) - 32 * sc, status_h), pal::TextMuted);

    if (g_ui.openDropdown == 1) {
        int act = (g_ui.state.sea == azp::SeaCondition::CalmWater) ? ID_BTN_CALM
                : (g_ui.state.sea == azp::SeaCondition::AgainstCurrent) ? ID_BTN_CURRENT : ID_BTN_ICE;
        draw_dropdown_menu(g, g_dd_anchor_sea, {
            {ID_BTN_CALM, L"Спокойная вода"},
            {ID_BTN_CURRENT, L"Против течения"},
            {ID_BTN_ICE, L"Лёд"}
        }, act, sc);
    } else if (g_ui.openDropdown == 2) {
        draw_dropdown_menu(g, g_dd_anchor_meas, {
            {ID_BTN_BURST10, L"Начать замер 10с (10 отсч.)"},
            {ID_BTN_SAVE_VESSEL, L"Оставить на судне (.svgb / .csv / .json)"},
            {ID_BTN_SEND_SHORE, L"Отправить на берег (пакет + HTML)"}
        }, g_ui.burstRunning ? ID_BTN_BURST10 : 0, sc);
    } else if (g_ui.openDropdown == 3) {
        std::vector<std::pair<int, std::wstring>> items;
        int act = ID_BTN_SENSOR_BASE;
        for (int i = 0; i < 9; ++i) {
            std::string sk = svg::kSensorKeys[i];
            if (g_ui.state.active_sensor == sk) act = ID_BTN_SENSOR_BASE + i;
            items.emplace_back(ID_BTN_SENSOR_BASE + i, L"Д" + std::to_wstring(i + 1) + L": " + u8w(g_ui.state.cfg.get_sensor_name(sk)));
        }
        draw_dropdown_menu(g, g_dd_anchor_sens, items, act, sc);
    } else if (g_ui.openDropdown == 4) {
        draw_dropdown_menu(g, g_dd_anchor_res, {
            {ID_RES_BASE + 0, L"1280 × 720 (HD)"},
            {ID_RES_BASE + 1, L"1366 × 768 (Ноутбук)"},
            {ID_RES_BASE + 2, L"1600 × 900 (HD+)"},
            {ID_RES_BASE + 3, L"1920 × 1080 (Full HD)"},
            {ID_RES_BASE + 4, L"На весь экран"}
        }, ID_RES_BASE + g_ui.resPreset, sc);
    } else if (g_ui.openDropdown == 5) {
        std::vector<std::pair<int, std::wstring>> items;
        int act = ID_FAULT_BASE;
        const auto& fm = fault_menu_items();
        for (std::size_t i = 0; i < fm.size(); ++i) {
            if (g_ui.state.active_fault == fm[i].first) act = ID_FAULT_BASE + static_cast<int>(i);
            items.emplace_back(ID_FAULT_BASE + static_cast<int>(i), fm[i].second);
        }
        draw_dropdown_menu(g, g_dd_anchor_fault, items, act, sc);
    }

    // Beautiful animated Russian maritime splash overlay during startup
    if (g_ui.splashActive) {
        SolidBrush dim(Color(235, 11, 31, 51));
        g.FillRectangle(&dim, 0, 0, w, h);
        REAL cw = 540.0f * sc, ch_s = 290.0f * sc;
        REAL cx = (w - cw) * 0.5f, cy = (h - ch_s) * 0.5f;
        fill_round_rect(g, cx, cy, cw, ch_s, 16.0f * sc, pal::Surface, &pal::BorderStrong, 1.5f);
        LinearGradientBrush topG(PointF(cx, cy), PointF(cx + cw, cy), pal::HeaderDark, pal::HeaderMid);
        GraphicsPath gp; add_round_rect(gp, cx, cy, cw, 92.0f * sc, 16.0f * sc);
        g.FillPath(&topG, &gp);
        Font fH(L"Segoe UI", 22.0f * sc, FontStyleBold, UnitPixel);
        Font fS(L"Segoe UI", 12.0f * sc, FontStyleRegular, UnitPixel);
        Font fB(L"Segoe UI", 12.0f * sc, FontStyleBold, UnitPixel);
        draw_text(g, L"⚓  ПК «Азипод-Диагностика»", fH, RectF(cx + 24 * sc, cy + 16 * sc, cw - 48 * sc, 34 * sc), Color(255, 255, 255));
        draw_text(g, L"Российский комплекс вибродиагностики и контроля ВРК судна", fS, RectF(cx + 26 * sc, cy + 52 * sc, cw - 52 * sc, 24 * sc), Color(186, 230, 253));

        double prog = std::clamp(g_ui.splashTick / 16.0, 0.0, 1.0);
        const wchar_t* stage = (prog < 0.35) ? L"Инициализация модулей ЦОС (БПФ и огибающая Гильберта)..."
                             : (prog < 0.72) ? L"Загрузка эталонных спектров и калибровка РМРС / ISO 10816-3..."
                             : L"Подготовка графического интерфейса судомеханика...";
        draw_text(g, stage, fB, RectF(cx + 28 * sc, cy + 124 * sc, cw - 56 * sc, 24 * sc), pal::HeaderDark);
        draw_progress_bar(g, cx + 28 * sc, cy + 160 * sc, cw - 56 * sc, 14 * sc, prog, pal::Accent);
        draw_text(g, fmt_d(prog * 100.0, 0) + L"%  •  Готовность 9 каналов + телеметрия масла/угла", fS,
                  RectF(cx + 28 * sc, cy + 186 * sc, cw - 56 * sc, 22 * sc), pal::TextMuted);
        draw_pill(g, cx + 28 * sc, cy + ch_s - 46 * sc, 180 * sc, 26 * sc, L"РМРС • ГОСТ ИСО 10816", pal::AccentSoft, pal::Accent, 10.5f * sc);
        draw_text(g, L"Нажмите в любом месте или подождите...", fS, RectF(cx + 220 * sc, cy + ch_s - 44 * sc, cw - 248 * sc, 22 * sc), pal::TextSubtle, StringAlignmentFar);
    }

    BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

static bool try_rotate_pod(HWND hwnd, POINT pt, bool start_drag) {
    if (g_ui.activeTab != 2) return false;
    auto hit_dial = [&](float cx, float cy, float rad) {
        float dx = pt.x - cx, dy = pt.y - cy;
        return (dx * dx + dy * dy) <= (rad * 1.25f) * (rad * 1.25f);
    };
    if (start_drag) {
        if (hit_dial(g_ui.portCx, g_ui.portCy, g_ui.portRad)) g_ui.draggingPod = 1;
        else if (hit_dial(g_ui.stbdCx, g_ui.stbdCy, g_ui.stbdRad)) g_ui.draggingPod = 2;
        else return false;
        SetCapture(hwnd);
    }
    if (g_ui.draggingPod == 0) return false;
    float cx = (g_ui.draggingPod == 1) ? g_ui.portCx : g_ui.stbdCx;
    float cy = (g_ui.draggingPod == 1) ? g_ui.portCy : g_ui.stbdCy;
    double deg = std::atan2(pt.y - cy, pt.x - cx) * 180.0 / 3.14159265358979 + 90.0;
    while (deg > 180.0) deg -= 360.0;
    while (deg < -180.0) deg += 360.0;
    if (g_ui.draggingPod == 1) g_ui.state.apply_azimuth_load(false, std::round(deg), true);
    else g_ui.state.apply_azimuth_load(true, std::round(deg), true);
    g_ui.state.status_line = "Угол ВРК: PORT " + std::to_string(static_cast<int>(g_ui.state.port_aux.azimuth_deg))
                           + "° | STBD " + std::to_string(static_cast<int>(g_ui.state.stbd_aux.azimuth_deg)) + "°";
    InvalidateRect(hwnd, nullptr, FALSE);
    return true;
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: SetTimer(hwnd, ID_TIMER_ANIM, 100, nullptr); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC hdc = BeginPaint(hwnd, &ps);
            paint_app(hwnd, hdc);
            EndPaint(hwnd, &ps); return 0;
        }
        case WM_MOUSEMOVE: {
            POINT pt{static_cast<SHORT>(LOWORD(lp)), static_cast<SHORT>(HIWORD(lp))};
            if (g_ui.draggingPod != 0) { try_rotate_pod(hwnd, pt, false); return 0; }
            if (g_ui.plotDragging && g_ui.activeTab == 3) {
                double dx_px = static_cast<double>(pt.x - g_ui.plotDragStart.x);
                double pw = std::max(1.0, static_cast<double>(g_ui.plotRect.right - g_ui.plotRect.left));
                double full_span = (g_ui.plotMode == PLOT_TIME) ? 14.0 : (g_ui.plotMode == PLOT_VEL ? 600.0 : g_ui.plotMode == PLOT_ACC ? 1200.0 : g_ui.plotMode == PLOT_ENV ? 400.0 : 132.0);
                double base_win = (g_ui.plotMode == PLOT_TIME) ? 2.0 : full_span;
                double vis_span = std::min(full_span, base_win / std::max(0.25, g_ui.plotZoomX));
                g_ui.plotPanX = g_ui.plotPanStartX - (dx_px / pw) * vis_span;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            int hov = 0;
            for (const auto& hb : g_dd_hits) if (PtInRect(&hb.rc, pt)) { hov = hb.id; break; }
            if (hov == 0) for (const auto& hb : g_hits) if (PtInRect(&hb.rc, pt)) { hov = hb.id; break; }
            if (hov != g_hover_id) { g_hover_id = hov; SetCursor(LoadCursor(nullptr, hov ? IDC_HAND : IDC_ARROW)); InvalidateRect(hwnd, nullptr, FALSE); }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            if (g_ui.splashActive) { g_ui.splashActive = false; InvalidateRect(hwnd, nullptr, FALSE); return 0; }
            POINT pt{static_cast<SHORT>(LOWORD(lp)), static_cast<SHORT>(HIWORD(lp))};
            for (const auto& hb : g_dd_hits) if (PtInRect(&hb.rc, pt)) { handle_command(hwnd, hb.id); return 0; }
            for (const auto& hb : g_hits) if (PtInRect(&hb.rc, pt)) { handle_command(hwnd, hb.id); return 0; }
            if (g_ui.openDropdown != 0) { g_ui.openDropdown = 0; InvalidateRect(hwnd, nullptr, FALSE); return 0; }
            if (g_ui.activeTab == 3 && PtInRect(&g_ui.plotRect, pt)) {
                g_ui.plotDragging = true;
                g_ui.plotDragStart = pt;
                g_ui.plotPanStartX = g_ui.plotPanX;
                SetCapture(hwnd);
                return 0;
            }
            if (try_rotate_pod(hwnd, pt, true)) return 0;
            return 0;
        }
        case WM_LBUTTONUP: {
            if (g_ui.draggingPod != 0) {
                bool was_stbd = (g_ui.draggingPod == 2);
                double az = was_stbd ? g_ui.state.stbd_aux.azimuth_deg : g_ui.state.port_aux.azimuth_deg;
                g_ui.draggingPod = 0;
                ReleaseCapture();
                g_ui.state.apply_azimuth_load(was_stbd, az, false);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            if (g_ui.plotDragging) { g_ui.plotDragging = false; ReleaseCapture(); }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (g_ui.activeTab == 3) {
                short delta = GET_WHEEL_DELTA_WPARAM(wp);
                double factor = (delta > 0) ? 1.25 : (1.0 / 1.25);
                g_ui.plotZoomX = std::clamp(g_ui.plotZoomX * factor, 0.25, 25.0);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            break;
        }
        case WM_TIMER: {
            if (wp == ID_TIMER_ANIM) {
                if (g_ui.splashActive) {
                    g_ui.splashTick++;
                    if (g_ui.splashTick >= 18) g_ui.splashActive = false;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                g_ui.animPhase += 0.14;
                if (g_ui.openDropdown == 0 && g_ui.draggingPod == 0) {
                    if (g_ui.livePlots && g_ui.activeTab == 3) {
                        g_ui.livePhase += 0.08;
                        g_ui.state.step_realtime(g_ui.livePhase, true);
                        InvalidateRect(hwnd, nullptr, FALSE);
                    } else if (g_ui.activeTab == 0 || g_ui.activeTab == 1 || g_ui.activeTab == 2) {
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                }
            } else if (wp == ID_TIMER_BURST && g_ui.burstRunning) {
                g_ui.burstStep++;
                g_ui.burstBuf.push_back(g_ui.state.take_single_burst_sample(g_ui.burstStep, g_ui.state.active_sensor));
                if (g_ui.burstStep >= 10) {
                    KillTimer(hwnd, ID_TIMER_BURST); g_ui.burstRunning = false;
                    g_ui.state.finalize_burst(g_ui.state.active_sensor, g_ui.burstBuf);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    MessageBoxW(hwnd, u8w(g_ui.state.last_burst.summary_note).c_str(), L"10-секундный замер завершён", MB_OK | MB_ICONINFORMATION);
                } else InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace azp_ui

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {
    Gdiplus::GdiplusStartupInput gsi;
    Gdiplus::GdiplusStartup(&azp_ui::g_ui.gdiplusToken, &gsi, nullptr);
    WNDCLASSW wc{}; wc.lpfnWndProc = azp_ui::WndProc; wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = L"AzipodGuardModernWnd";
    RegisterClassW(&wc);
    HWND hwnd = CreateWindowExW(0, L"AzipodGuardModernWnd",
        L"ПК «Азипод-Диагностика» — Мониторинг и диагностика ВРК (РМРС / ISO 10816-3)",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1340, 820, nullptr, nullptr, hInst, nullptr);
    if (!hwnd) return 1;
    ShowWindow(hwnd, nCmdShow); UpdateWindow(hwnd);
    MSG msg{}; while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    Gdiplus::GdiplusShutdown(azp_ui::g_ui.gdiplusToken);
    return static_cast<int>(msg.wParam);
}
