#include "ui_state.hpp"

#include <shellapi.h>
#include <algorithm>
#include <cmath>

namespace azp_ui {

UiCtx g_ui;

void recreate_fonts() {
    if (g_ui.fUi) DeleteObject(g_ui.fUi);
    if (g_ui.fBold) DeleteObject(g_ui.fBold);
    if (g_ui.fMono) DeleteObject(g_ui.fMono);
    int h = -static_cast<int>(std::round(13.0 * g_ui.scale));
    int hm = -static_cast<int>(std::round(12.0 * g_ui.scale));
    g_ui.fUi = CreateFontW(h, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_ui.fBold = CreateFontW(h, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_ui.fMono = CreateFontW(hm, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
}

void set_font(HWND h, HFONT f) { if (h) SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE); }

void layout_controls(int w, int h) {
    int pad = static_cast<int>(10 * g_ui.scale);
    int btnH = static_cast<int>(30 * g_ui.scale);
    int statusH = 24;
    int x = pad, y = pad;
    int widths[] = {130, 128, 86, 158, 138, 146, 136, 120, 56, 56, 56, 56, 90};
    for (std::size_t i = 0; i < g_ui.topBtns.size() && i < 13; ++i) {
        int bw = static_cast<int>(widths[i] * g_ui.scale);
        if (x + bw > w - pad) { x = pad; y += btnH + 4; }
        MoveWindow(g_ui.topBtns[i], x, y, bw, btnH, TRUE); x += bw + 4;
    }
    int topEnd = y + btnH + pad;
    MoveWindow(g_ui.hTab, pad, topEnd, w - 2 * pad, h - topEnd - statusH - pad, TRUE);
    MoveWindow(g_ui.hStatus, 0, h - statusH, w, statusH, TRUE);

    RECT trc; GetClientRect(g_ui.hTab, &trc);
    TabCtrl_AdjustRect(g_ui.hTab, FALSE, &trc);
    MapWindowPoints(g_ui.hTab, g_ui.hwnd, reinterpret_cast<LPPOINT>(&trc), 2);
    int cx = trc.left + pad, cy = trc.top + pad, cw = (trc.right - trc.left) - 2 * pad, ch = (trc.bottom - trc.top) - 2 * pad;

    MoveWindow(g_ui.hEditMonitor, cx, cy, cw, ch, TRUE);

    int sbx = cx, sbw = std::max(72, (cw - 32) / 9);
    for (int i = 0; i < 9; ++i) { MoveWindow(g_ui.tab1Ctrls[i], sbx, cy, sbw, btnH, TRUE); sbx += sbw + 4; }
    int pbx = cx, pby = cy + btnH + 6, pbw = std::max(100, (cw - 20) / 6);
    for (int i = 0; i < 6; ++i) { MoveWindow(g_ui.tab1Ctrls[9 + i], pbx, pby, pbw, btnH, TRUE); pbx += pbw + 4; }
    MoveWindow(g_ui.hEditSensors, cx, pby + btnH + 8, cw, ch - 2 * btnH - 14, TRUE);

    MoveWindow(g_ui.hCanvasThrusters, cx, cy, cw, ch, TRUE);

    int mbx = cx, mbw = std::max(110, (cw - 16) / 5);
    for (int i = 0; i < 5; ++i) { MoveWindow(g_ui.tab3Ctrls[i], mbx, cy, mbw, btnH, TRUE); mbx += mbw + 4; }
    MoveWindow(g_ui.hCanvasPlot, cx, cy + btnH + 8, cw, ch - btnH - 8, TRUE);

    MoveWindow(g_ui.tab4Ctrls[0], cx, cy, static_cast<int>(180 * g_ui.scale), btnH, TRUE);
    MoveWindow(g_ui.tab4Ctrls[1], cx + static_cast<int>(186 * g_ui.scale), cy, static_cast<int>(180 * g_ui.scale), btnH, TRUE);
    MoveWindow(g_ui.tab4Ctrls[2], cx + static_cast<int>(372 * g_ui.scale), cy, static_cast<int>(130 * g_ui.scale), btnH, TRUE);
    MoveWindow(g_ui.hListFiles, cx, cy + btnH + 8, cw, ch - btnH - 8, TRUE);
    MoveWindow(g_ui.hEditHelp, cx, cy, cw, ch, TRUE);
}

HWND mk_btn(HWND p, const wchar_t* t, int id) {
    return CreateWindowExW(0, L"BUTTON", t, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 100, 28, p, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
}

LRESULT CALLBACK CanvasProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps; HDC hdc = BeginPaint(hwnd, &ps); RECT rc; GetClientRect(hwnd, &rc);
        if (hwnd == g_ui.hCanvasThrusters) draw_thrusters_canvas(hdc, rc);
        else if (hwnd == g_ui.hCanvasPlot) draw_plot_canvas(hdc, rc);
        EndPaint(hwnd, &ps); return 0;
    }
    return (msg == WM_ERASEBKGND) ? 1 : DefWindowProcW(hwnd, msg, wp, lp);
}
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            g_ui.hwnd = hwnd; g_ui.brBg = CreateSolidBrush(CLR_BG); g_ui.brCard = CreateSolidBrush(CLR_CARD); recreate_fonts();
            g_ui.topBtns = {
                mk_btn(hwnd, L"Спокойная вода", ID_BTN_CALM), mk_btn(hwnd, L"Против течения", ID_BTN_CURRENT),
                mk_btn(hwnd, L"Лёд", ID_BTN_ICE), mk_btn(hwnd, L"Замер 10с (10 отсч.)", ID_BTN_BURST10),
                mk_btn(hwnd, L"Сохранить на судне", ID_BTN_SAVE_VESSEL), mk_btn(hwnd, L"Отправить на берег", ID_BTN_SEND_SHORE),
                mk_btn(hwnd, L"Анализ / Прогноз", ID_BTN_ANALYZE), mk_btn(hwnd, L"Загрузить NB512", ID_BTN_LOAD_NB512),
                mk_btn(hwnd, L"100%", ID_BTN_SCALE_100), mk_btn(hwnd, L"115%", ID_BTN_SCALE_115),
                mk_btn(hwnd, L"125%", ID_BTN_SCALE_125), mk_btn(hwnd, L"150%", ID_BTN_SCALE_150),
                mk_btn(hwnd, L"Под экран", ID_BTN_FIT_SCREEN)
            };
            for (HWND b : g_ui.topBtns) set_font(b, g_ui.fUi);
            g_ui.hTab = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 100, 100, hwnd, reinterpret_cast<HMENU>(ID_TAB), GetModuleHandleW(nullptr), nullptr);
            set_font(g_ui.hTab, g_ui.fBold);
            const wchar_t* tabs[] = {L"Мониторинг", L"Датчики", L"Движители", L"Графики (Спектры)", L"Файлы", L"Инструкция"};
            for (int i = 0; i < 6; ++i) { TCITEMW ti{}; ti.mask = TCIF_TEXT; ti.pszText = const_cast<wchar_t*>(tabs[i]); TabCtrl_InsertItem(g_ui.hTab, i, &ti); }
            g_ui.hStatus = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0, 0, 0, 0, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
            set_font(g_ui.hStatus, g_ui.fUi);
            g_ui.hEditMonitor = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL, 0, 0, 100, 100, hwnd, reinterpret_cast<HMENU>(ID_EDIT_MONITOR), GetModuleHandleW(nullptr), nullptr);
            set_font(g_ui.hEditMonitor, g_ui.fMono); g_ui.tab0Ctrls.push_back(g_ui.hEditMonitor);
            const wchar_t* sL[9] = {L"Д1 PORT NDE", L"Д2 PORT DE", L"Д3 PORT Ось", L"Д4 PORT DE2", L"Д5 STBD NDE", L"Д6 STBD DE", L"Д7 STBD Ось", L"Д8 STBD DE2", L"Д9 ГЭС/ДГ"};
            for (int i = 0; i < 9; ++i) { HWND b = mk_btn(hwnd, sL[i], ID_BTN_SENSOR_BASE + i); set_font(b, g_ui.fUi); g_ui.tab1Ctrls.push_back(b); }
            const wchar_t* pL[6] = {L"Обороты (RPM)", L"Угол ВРК (°)", L"Темп. масла (°C)", L"Железо Fe (ppm)", L"Вода H2O (ppm)", L"Вибрация (СКЗ)"};
            for (int i = 0; i < 6; ++i) { HWND b = mk_btn(hwnd, pL[i], ID_BTN_PARAM_RPM + i); set_font(b, g_ui.fUi); g_ui.tab1Ctrls.push_back(b); }
            g_ui.hEditSensors = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL, 0, 0, 100, 100, hwnd, reinterpret_cast<HMENU>(ID_EDIT_SENSORS), GetModuleHandleW(nullptr), nullptr);
            set_font(g_ui.hEditSensors, g_ui.fMono); g_ui.tab1Ctrls.push_back(g_ui.hEditSensors);
            g_ui.hCanvasThrusters = CreateWindowExW(0, L"AzpCanvas", L"", WS_CHILD, 0, 0, 100, 100, hwnd, reinterpret_cast<HMENU>(ID_CANVAS_THRUSTERS), GetModuleHandleW(nullptr), nullptr);
            g_ui.tab2Ctrls.push_back(g_ui.hCanvasThrusters);
            const wchar_t* mL[5] = {L"Временной сигнал", L"БПФ Скорость", L"БПФ Ускорение", L"Огибающая Гильберта", L"Тренд и прогноз RUL"};
            for (int i = 0; i < 5; ++i) { HWND b = mk_btn(hwnd, mL[i], ID_BTN_PLOT_TIME + i); set_font(b, g_ui.fUi); g_ui.tab3Ctrls.push_back(b); }
            g_ui.hCanvasPlot = CreateWindowExW(0, L"AzpCanvas", L"", WS_CHILD, 0, 0, 100, 100, hwnd, reinterpret_cast<HMENU>(ID_CANVAS_PLOT), GetModuleHandleW(nullptr), nullptr);
            g_ui.tab3Ctrls.push_back(g_ui.hCanvasPlot);
            HWND bV = mk_btn(hwnd, L"Открыть архив судна", ID_BTN_OPEN_VESSEL);
            HWND bS = mk_btn(hwnd, L"Открыть экспорт берега", ID_BTN_OPEN_SHORE);
            HWND bR = mk_btn(hwnd, L"Обновить", ID_BTN_REFRESH_FILES);
            set_font(bV, g_ui.fUi); set_font(bS, g_ui.fUi); set_font(bR, g_ui.fUi);
            g_ui.hListFiles = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"", WS_CHILD | WS_VSCROLL | LBS_NOTIFY, 0, 0, 100, 100, hwnd, reinterpret_cast<HMENU>(ID_LIST_FILES), GetModuleHandleW(nullptr), nullptr);
            set_font(g_ui.hListFiles, g_ui.fMono); g_ui.tab4Ctrls = {bV, bS, bR, g_ui.hListFiles};
            g_ui.hEditHelp = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", kHelpText, WS_CHILD | ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL, 0, 0, 100, 100, hwnd, reinterpret_cast<HMENU>(ID_EDIT_HELP), GetModuleHandleW(nullptr), nullptr);
            set_font(g_ui.hEditHelp, g_ui.fUi); g_ui.tab5Ctrls.push_back(g_ui.hEditHelp);
            show_tab(0); return 0;
        }
        case WM_SIZE: layout_controls(LOWORD(lp), HIWORD(lp)); return 0;
        case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: {
            HDC hdc = reinterpret_cast<HDC>(wp); SetTextColor(hdc, CLR_TEXT); SetBkColor(hdc, CLR_CARD);
            return reinterpret_cast<LRESULT>(g_ui.brCard);
        }
        case WM_NOTIFY: {
            auto* hdr = reinterpret_cast<NMHDR*>(lp);
            if (hdr && hdr->idFrom == ID_TAB && hdr->code == TCN_SELCHANGE) show_tab(TabCtrl_GetCurSel(g_ui.hTab));
            return 0;
        }
        case WM_TIMER: {
            if (wp == ID_TIMER_BURST && g_ui.burstRunning) {
                g_ui.burstStep++;
                g_ui.burstBuf.push_back(g_ui.state.take_single_burst_sample(g_ui.burstStep, g_ui.state.active_sensor));
                if (g_ui.burstStep >= 10) {
                    KillTimer(hwnd, ID_TIMER_BURST); g_ui.burstRunning = false;
                    g_ui.state.finalize_burst(g_ui.state.active_sensor, g_ui.burstBuf); refresh_all_views();
                    MessageBoxW(hwnd, u8w(g_ui.state.last_burst.summary_note).c_str(), L"10-секундный замер завершён", MB_OK | MB_ICONINFORMATION);
                } else update_status_bar();
            }
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == ID_BTN_CALM) { g_ui.state.simulate_sea(azp::SeaCondition::CalmWater); refresh_all_views(); }
            else if (id == ID_BTN_CURRENT) { g_ui.state.simulate_sea(azp::SeaCondition::AgainstCurrent); refresh_all_views(); }
            else if (id == ID_BTN_ICE) { g_ui.state.simulate_sea(azp::SeaCondition::Ice); refresh_all_views(); }
            else if (id == ID_BTN_BURST10 && !g_ui.burstRunning) { g_ui.burstRunning = true; g_ui.burstStep = 0; g_ui.burstBuf.clear(); SetTimer(hwnd, ID_TIMER_BURST, 1000, nullptr); update_status_bar(); }
            else if (id == ID_BTN_SAVE_VESSEL) {
                std::string err; auto p = g_ui.state.save_current_to_vessel(&err); refresh_all_views();
                if (!p.empty()) MessageBoxW(hwnd, (L"Данные сохранены на судне:\n" + p.wstring()).c_str(), L"Архив судна", MB_OK | MB_ICONINFORMATION);
            } else if (id == ID_BTN_SEND_SHORE) {
                std::string err; auto p = g_ui.state.export_vessel_to_shore(&err); refresh_all_views();
                if (!p.empty()) MessageBoxW(hwnd, (L"Пакет для берега сформирован:\n" + p.wstring() + L"\n\nВнутри: замеры, shore_summary.csv, manifest.json, shore_report.html").c_str(), L"Отправка на берег", MB_OK | MB_ICONINFORMATION);
            } else if (id == ID_BTN_ANALYZE) {
                g_ui.state.run_diagnostics(); g_ui.state.run_forecast_and_analysis(); refresh_all_views();
                MessageBoxW(hwnd, u8w(g_ui.state.build_analysis_report_text()).c_str(), L"Анализ и прогноз (RUL)", MB_OK | MB_ICONINFORMATION);
            } else if (id == ID_BTN_LOAD_NB512) {
                if (!g_ui.state.nb512_entries.empty()) { g_ui.state.load_nb512_entry(static_cast<std::size_t>(g_ui.nb512Cursor++ % g_ui.state.nb512_entries.size())); refresh_all_views(); }
                else MessageBoxW(hwnd, L"Файл data\\nb512_procheck.svgb не найден.", L"NB 512", MB_OK | MB_ICONWARNING);
            } else if (id >= ID_BTN_SENSOR_BASE && id < ID_BTN_SENSOR_BASE + 9) { g_ui.state.active_sensor = svg::kSensorKeys[id - ID_BTN_SENSOR_BASE]; refresh_all_views(); }
            else if (id >= ID_BTN_PARAM_RPM && id <= ID_BTN_PARAM_VIBRO) { g_ui.selectedParam = id - ID_BTN_PARAM_RPM; refresh_sensors_text(); }
            else if (id >= ID_BTN_PLOT_TIME && id <= ID_BTN_PLOT_RUL) { g_ui.plotMode = static_cast<PlotMode>(id - ID_BTN_PLOT_TIME); if (g_ui.hCanvasPlot) InvalidateRect(g_ui.hCanvasPlot, nullptr, TRUE); }
            else if (id == ID_BTN_OPEN_VESSEL) ShellExecuteW(hwnd, L"open", g_ui.state.vessel_dir.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            else if (id == ID_BTN_OPEN_SHORE) ShellExecuteW(hwnd, L"open", g_ui.state.shore_dir.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            else if (id == ID_BTN_REFRESH_FILES) { g_ui.state.refresh_file_list(); refresh_files_list(); }
            else if (id == ID_BTN_SCALE_100 || id == ID_BTN_SCALE_115 || id == ID_BTN_SCALE_125 || id == ID_BTN_SCALE_150) {
                g_ui.scale = (id == ID_BTN_SCALE_100) ? 1.0 : (id == ID_BTN_SCALE_115) ? 1.15 : (id == ID_BTN_SCALE_125) ? 1.25 : 1.5;
                recreate_fonts();
                for (HWND b : g_ui.topBtns) set_font(b, g_ui.fUi);
                set_font(g_ui.hTab, g_ui.fBold);
                set_font(g_ui.hEditMonitor, g_ui.fMono);
                set_font(g_ui.hEditSensors, g_ui.fMono);
                set_font(g_ui.hListFiles, g_ui.fMono);
                set_font(g_ui.hEditHelp, g_ui.fUi);
                for (int i = 0; i < 15; ++i) set_font(g_ui.tab1Ctrls[i], g_ui.fUi);
                for (int i = 0; i < 5; ++i) set_font(g_ui.tab3Ctrls[i], g_ui.fUi);
                RECT rc; GetClientRect(hwnd, &rc);
                layout_controls(rc.right - rc.left, rc.bottom - rc.top);
                refresh_all_views();
            } else if (id == ID_BTN_FIT_SCREEN) {
                ShowWindow(hwnd, SW_MAXIMIZE);
            }
            return 0;
        }
        case WM_DESTROY: {
            if (g_ui.brBg) DeleteObject(g_ui.brBg);
            if (g_ui.brCard) DeleteObject(g_ui.brCard);
            if (g_ui.fUi) DeleteObject(g_ui.fUi);
            if (g_ui.fBold) DeleteObject(g_ui.fBold);
            if (g_ui.fMono) DeleteObject(g_ui.fMono);
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace azp_ui

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_TAB_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);
    WNDCLASSW wcCanvas{};
    wcCanvas.lpfnWndProc = azp_ui::CanvasProc;
    wcCanvas.hInstance = hInst;
    wcCanvas.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wcCanvas.lpszClassName = L"AzpCanvas";
    RegisterClassW(&wcCanvas);
    WNDCLASSW wc{};
    wc.lpfnWndProc = azp_ui::WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(azp_ui::CLR_BG);
    wc.lpszClassName = L"AzipodGuardMainWnd";
    RegisterClassW(&wc);
    HWND hwnd = CreateWindowExW(
        0, L"AzipodGuardMainWnd",
        L"AzipodGuard — Мониторинг и диагностика азиподов (PORT / STBD)",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1280, 780,
        nullptr, nullptr, hInst, nullptr);
    if (!hwnd) return 1;
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}
