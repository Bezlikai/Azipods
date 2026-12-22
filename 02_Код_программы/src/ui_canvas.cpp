#include "ui_state.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace azp_ui {

void draw_thrusters_canvas(HDC hdc, const RECT& rc) {
    HBRUSH bg = CreateSolidBrush(CLR_CARD);
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);
    HPEN border = CreatePen(PS_SOLID, 1, CLR_BORDER);
    SelectObject(hdc, border);
    SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    DeleteObject(border);

    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, g_ui.fBold);
    SetTextColor(hdc, CLR_NAVY);
    RECT tr{rc.left + 16, rc.top + 10, rc.right - 16, rc.top + 36};
    std::wstring title = L"Схема движителей Azipod (PORT и STBD) — режим: " + u8w(azp::sea_condition_label(g_ui.state.sea));
    DrawTextW(hdc, title.c_str(), -1, &tr, DT_LEFT | DT_SINGLELINE);

    auto draw_pod = [&](int cx, int cy, int rad, const std::wstring& label, const azp::AuxTelemetry& aux, const char* sk) {
        std::string z = "A"; double vel = 0.0; double hi = 100.0;
        if (g_ui.state.diagnostics.count(sk)) {
            z = g_ui.state.diagnostics.at(sk).iso_zone;
            vel = g_ui.state.diagnostics.at(sk).rms_vel_mms;
        }
        if (g_ui.state.predictions.count(sk)) hi = g_ui.state.predictions.at(sk).health_index;

        HPEN ringPen = CreatePen(PS_SOLID, 2, CLR_BORDER);
        SelectObject(hdc, ringPen);
        Ellipse(hdc, cx - rad, cy - rad, cx + rad, cy + rad);
        DeleteObject(ringPen);

        double ang = (aux.azimuth_deg - 90.0) * 3.14159265358979 / 180.0;
        int x1 = cx + static_cast<int>(std::cos(ang) * (rad * 0.72));
        int y1 = cy + static_cast<int>(std::sin(ang) * (rad * 0.72));
        int x2 = cx - static_cast<int>(std::cos(ang) * (rad * 0.48));
        int y2 = cy - static_cast<int>(std::sin(ang) * (rad * 0.48));
        HPEN podPen = CreatePen(PS_SOLID, 16, zone_color(z));
        SelectObject(hdc, podPen);
        MoveToEx(hdc, x2, y2, nullptr); LineTo(hdc, x1, y1);
        DeleteObject(podPen);

        HPEN arrowPen = CreatePen(PS_SOLID, 3, CLR_TEXT);
        SelectObject(hdc, arrowPen);
        MoveToEx(hdc, x1, y1, nullptr);
        LineTo(hdc, x1 + static_cast<int>(std::cos(ang + 2.5) * 18), y1 + static_cast<int>(std::sin(ang + 2.5) * 18));
        MoveToEx(hdc, x1, y1, nullptr);
        LineTo(hdc, x1 + static_cast<int>(std::cos(ang - 2.5) * 18), y1 + static_cast<int>(std::sin(ang - 2.5) * 18));
        DeleteObject(arrowPen);

        HBRUSH hubBr = CreateSolidBrush(CLR_NAVY);
        SelectObject(hdc, hubBr);
        Ellipse(hdc, cx - 10, cy - 10, cx + 10, cy + 10);
        DeleteObject(hubBr);

        SelectObject(hdc, g_ui.fBold); SetTextColor(hdc, CLR_TEXT);
        RECT lr{cx - rad - 30, cy + rad + 10, cx + rad + 30, cy + rad + 34};
        DrawTextW(hdc, label.c_str(), -1, &lr, DT_CENTER | DT_SINGLELINE);

        SelectObject(hdc, g_ui.fUi);
        std::wstring info = L"Обороты: " + fmt_d(aux.rpm, 1) + L" об/мин\nУгол: " + fmt_d(aux.azimuth_deg, 1) +
            L"°\nМасло: " + fmt_d(aux.oil_temp_c, 1) + L" °C\nFe: " + fmt_d(aux.oil_iron_ppm, 0) +
            L" ppm | H2O: " + fmt_d(aux.oil_water_ppm, 0) + L" ppm\nСКЗ: " + fmt_d(vel, 2) +
            L" мм/с (Зона " + u8w(z) + L")\nЗдоровье: " + fmt_d(hi, 1) + L" %";
        RECT ir{cx - rad - 40, cy + rad + 38, cx + rad + 40, cy + rad + 185};
        DrawTextW(hdc, info.c_str(), -1, &ir, DT_CENTER);
    };

    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    int rad = std::max(50, std::min(w / 6, h / 4));
    int cy = rc.top + 48 + rad;
    draw_pod(rc.left + w / 3, cy, rad, L"Azipod PORT (Левый борт)", g_ui.state.port_aux, "sensor_1");
    draw_pod(rc.left + (2 * w) / 3, cy, rad, L"Azipod STBD (Правый борт)", g_ui.state.stbd_aux, "sensor_5");
}

void draw_plot_canvas(HDC hdc, const RECT& rc) {
    HBRUSH bg = CreateSolidBrush(CLR_CARD);
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);
    HPEN border = CreatePen(PS_SOLID, 1, CLR_BORDER);
    SelectObject(hdc, border);
    SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    DeleteObject(border);

    const std::string& key = g_ui.state.active_sensor;
    if (!g_ui.state.diagnostics.count(key)) return;
    const auto& d = g_ui.state.diagnostics.at(key);

    std::vector<double> xs, ys;
    std::wstring title, xlabel, ylabel;
    double y_warn = -1.0, y_alarm = -1.0;

    if (g_ui.plotMode == PLOT_TIME && g_ui.state.current_frame.channels.count(key)) {
        title = L"Временной сигнал — " + u8w(key); xlabel = L"Время, с"; ylabel = L"Ускорение, м/с²";
        const auto& sig = g_ui.state.current_frame.channels.at(key);
        std::size_t n = std::min<std::size_t>(sig.size(), 1000);
        for (std::size_t i = 0; i < n; ++i) { xs.push_back(double(i) / g_ui.state.current_frame.sample_rate_hz); ys.push_back(sig[i]); }
    } else if (g_ui.plotMode == PLOT_VEL) {
        title = L"Спектр БПФ (Виброскорость) — " + u8w(key); xlabel = L"Частота, Гц"; ylabel = L"Амплитуда, мм/с";
        for (std::size_t i = 0; i < d.freqs.size() && d.freqs[i] <= 400.0; ++i) { xs.push_back(d.freqs[i]); ys.push_back(d.amps_vel[i]); }
    } else if (g_ui.plotMode == PLOT_ACC) {
        title = L"Спектр БПФ (Виброускорение) — " + u8w(key); xlabel = L"Частота, Гц"; ylabel = L"Амплитуда, м/с²";
        for (std::size_t i = 0; i < d.freqs.size() && d.freqs[i] <= 800.0; ++i) { xs.push_back(d.freqs[i]); ys.push_back(d.amps_acc[i]); }
    } else if (g_ui.plotMode == PLOT_ENV) {
        title = L"Огибающая Гильберта — " + u8w(key); xlabel = L"Частота, Гц"; ylabel = L"Амплитуда, отн. ед.";
        for (std::size_t i = 0; i < d.env_freqs.size() && d.env_freqs[i] <= 250.0; ++i) { xs.push_back(d.env_freqs[i]); ys.push_back(d.env_amps[i]); }
    } else {
        title = L"Тренд деградации и прогноз RUL — " + u8w(key); xlabel = L"Наработка, ч"; ylabel = L"СКЗ, мм/с";
        if (g_ui.state.history.count(key)) {
            for (const auto& hp : g_ui.state.history.at(key)) { xs.push_back(hp.running_hours); ys.push_back(hp.rms_vel_mms); }
        }
        y_warn = d.iso_zone_thresholds.b_max; y_alarm = d.iso_zone_thresholds.c_max;
    }

    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, g_ui.fBold); SetTextColor(hdc, CLR_NAVY);
    RECT tr{rc.left + 16, rc.top + 8, rc.right - 16, rc.top + 32};
    DrawTextW(hdc, title.c_str(), -1, &tr, DT_LEFT | DT_SINGLELINE);
    if (xs.size() < 2) return;

    int px = rc.left + 64, py = rc.top + 42, pw = (rc.right - rc.left) - 90, ph = (rc.bottom - rc.top) - 86;
    if (pw < 40 || ph < 40) return;
    double xmin = *std::min_element(xs.begin(), xs.end()), xmax = *std::max_element(xs.begin(), xs.end());
    double ymin = (g_ui.plotMode == PLOT_TIME) ? *std::min_element(ys.begin(), ys.end()) : 0.0;
    double ymax = *std::max_element(ys.begin(), ys.end());
    if (y_alarm > ymax) ymax = y_alarm * 1.1;
    if (xmax <= xmin) xmax = xmin + 1.0;
    if (ymax <= ymin) ymax = ymin + 1.0;

    HPEN gridPen = CreatePen(PS_DOT, 1, RGB(222, 228, 236));
    SelectObject(hdc, gridPen); SelectObject(hdc, g_ui.fUi); SetTextColor(hdc, CLR_MUTED);
    for (int i = 0; i <= 4; ++i) {
        int gy = py + ph - (ph * i) / 4;
        MoveToEx(hdc, px, gy, nullptr); LineTo(hdc, px + pw, gy);
        RECT lr{rc.left + 4, gy - 8, px - 6, gy + 10};
        DrawTextW(hdc, fmt_d(ymin + (ymax - ymin) * i / 4.0, 2).c_str(), -1, &lr, DT_RIGHT | DT_SINGLELINE);
        int gx = px + (pw * i) / 4;
        MoveToEx(hdc, gx, py, nullptr); LineTo(hdc, gx, py + ph);
        RECT xr{gx - 30, py + ph + 4, gx + 30, py + ph + 22};
        DrawTextW(hdc, fmt_d(xmin + (xmax - xmin) * i / 4.0, 1).c_str(), -1, &xr, DT_CENTER | DT_SINGLELINE);
    }
    DeleteObject(gridPen);

    if (y_warn > 0.0) {
        int wy = py + ph - static_cast<int>(((y_warn - ymin) / (ymax - ymin)) * ph);
        HPEN wp = CreatePen(PS_DASH, 1, CLR_ZONE_B); SelectObject(hdc, wp);
        MoveToEx(hdc, px, wy, nullptr); LineTo(hdc, px + pw, wy); DeleteObject(wp);
    }
    if (y_alarm > 0.0) {
        int ay = py + ph - static_cast<int>(((y_alarm - ymin) / (ymax - ymin)) * ph);
        HPEN ap = CreatePen(PS_DASH, 1, CLR_ZONE_D); SelectObject(hdc, ap);
        MoveToEx(hdc, px, ay, nullptr); LineTo(hdc, px + pw, ay); DeleteObject(ap);
    }

    HPEN curve = CreatePen(PS_SOLID, 2, CLR_NAVY); SelectObject(hdc, curve);
    for (std::size_t i = 0; i < xs.size(); ++i) {
        int x = px + static_cast<int>(((xs[i] - xmin) / (xmax - xmin)) * pw);
        int y = py + ph - static_cast<int>(((ys[i] - ymin) / (ymax - ymin)) * ph);
        if (i == 0) MoveToEx(hdc, x, y, nullptr); else LineTo(hdc, x, y);
    }
    DeleteObject(curve);

    RECT xr{px, py + ph + 20, px + pw, py + ph + 40};
    DrawTextW(hdc, xlabel.c_str(), -1, &xr, DT_CENTER | DT_SINGLELINE);
    RECT yr{px + 4, py + 2, px + 220, py + 22};
    DrawTextW(hdc, ylabel.c_str(), -1, &yr, DT_LEFT | DT_SINGLELINE);
}

} // namespace azp_ui
