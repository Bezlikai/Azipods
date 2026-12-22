#include "ui_state.hpp"
#include "ui_theme.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace azp_ui {

void render_plots_tab(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, float scale) {
    using namespace Gdiplus;
    fill_card(g, rc.X, rc.Y, rc.Width, rc.Height, 12.0f * scale, true);
    const std::string& key = g_ui.state.active_sensor;
    if (!g_ui.state.diagnostics.count(key)) return;
    const auto& d = g_ui.state.diagnostics.at(key);

    std::vector<double> xs, ys;
    std::wstring title, xlabel, ylabel;
    double y_warn = -1.0, y_alarm = -1.0;

    if (g_ui.plotMode == PLOT_TIME && g_ui.state.rt_history.count(key)) {
        title = L"Временной сигнал (Real-Time + История) — " + u8w(key) + L" (" + u8w(d.sensor_name) + L")";
        xlabel = L"Время, с (правый край — текущий момент)"; ylabel = L"Ускорение, м/с²";
        const auto& hist = g_ui.state.rt_history.at(key);
        double fs = g_ui.state.current_frame.sample_rate_hz > 1.0 ? g_ui.state.current_frame.sample_rate_hz : 2560.0;
        double span_sec = static_cast<double>(hist.size()) / fs;
        double t_end = g_ui.state.rt_total_sec;
        double t_start = std::max(0.0, t_end - span_sec);
        std::size_t step = std::max<std::size_t>(1, hist.size() / 2400);
        for (std::size_t i = 0; i < hist.size(); i += step) {
            xs.push_back(t_start + static_cast<double>(i) / fs);
            ys.push_back(hist[i]);
        }
    } else if (g_ui.plotMode == PLOT_VEL) {
        title = L"Спектр БПФ (Виброскорость) — " + u8w(key);
        xlabel = L"Частота, Гц"; ylabel = L"Амплитуда, мм/с";
        for (std::size_t i = 0; i < d.freqs.size() && d.freqs[i] <= 600.0; ++i) { xs.push_back(d.freqs[i]); ys.push_back(d.amps_vel[i]); }
    } else if (g_ui.plotMode == PLOT_ACC) {
        title = L"Спектр БПФ (Виброускорение) — " + u8w(key);
        xlabel = L"Частота, Гц"; ylabel = L"Амплитуда, м/с²";
        for (std::size_t i = 0; i < d.freqs.size() && d.freqs[i] <= 1200.0; ++i) { xs.push_back(d.freqs[i]); ys.push_back(d.amps_acc[i]); }
    } else if (g_ui.plotMode == PLOT_ENV) {
        title = L"Огибающая Гильберта (BPFO/BPFI) — " + u8w(key);
        xlabel = L"Частота, Гц"; ylabel = L"Амплитуда, отн. ед.";
        for (std::size_t i = 0; i < d.env_freqs.size() && d.env_freqs[i] <= 400.0; ++i) { xs.push_back(d.env_freqs[i]); ys.push_back(d.env_amps[i]); }
    } else {
        title = L"Тренд деградации и прогноз RUL — " + u8w(key);
        xlabel = L"Наработка, ч"; ylabel = L"СКЗ виброскорости, мм/с";
        if (g_ui.state.history.count(key)) {
            for (const auto& hp : g_ui.state.history.at(key)) { xs.push_back(hp.running_hours); ys.push_back(hp.rms_vel_mms); }
        }
        y_warn = d.iso_zone_thresholds.b_max; y_alarm = d.iso_zone_thresholds.c_max;
    }

    Font fTitle(L"Segoe UI", 14.0f * scale, FontStyleBold, UnitPixel);
    Font fLbl(L"Segoe UI", 10.5f * scale, FontStyleRegular, UnitPixel);
    draw_text(g, title, fTitle, RectF(rc.X + 18 * scale, rc.Y + 12 * scale, rc.Width - 360 * scale, 24 * scale), pal::HeaderDark);
    std::wstring zoomTxt = L"Зум: " + fmt_d(g_ui.plotZoomX, 1) + L"x  (Колесо мыши / тащи для сдвига)";
    draw_text(g, zoomTxt, fLbl, RectF(rc.X + rc.Width - 410 * scale, rc.Y + 14 * scale, 275 * scale, 20 * scale), pal::TextMuted, StringAlignmentFar);
    draw_pill(g, rc.X + rc.Width - 122 * scale, rc.Y + 12 * scale, 104 * scale, 22 * scale,
              L"ЗОНА " + u8w(d.iso_zone), zone_soft_col(d.iso_zone), zone_col(d.iso_zone), 10.5f * scale);
    if (xs.size() < 2) return;

    REAL px = rc.X + 64 * scale, py = rc.Y + 50 * scale;
    REAL pw = rc.Width - 92 * scale, ph = rc.Height - 96 * scale;
    if (pw < 40 || ph < 40) return;
    g_ui.plotRect = {static_cast<LONG>(px), static_cast<LONG>(py), static_cast<LONG>(px + pw), static_cast<LONG>(py + ph)};
    double full_min = *std::min_element(xs.begin(), xs.end());
    double full_max = *std::max_element(xs.begin(), xs.end());
    if (full_max <= full_min) full_max = full_min + 1.0;
    double full_span = full_max - full_min;

    g_ui.plotZoomX = std::clamp(g_ui.plotZoomX, 0.25, 25.0);
    double vis_span = 0.0, xmin = 0.0, xmax = 0.0;
    if (g_ui.plotMode == PLOT_TIME) {
        // At 1.0x show latest 2.0s; zooming OUT reveals up to 14s of past history!
        double base_win = std::min(2.0, full_span);
        vis_span = std::min(full_span, base_win / g_ui.plotZoomX);
        if (g_ui.plotZoomX <= 1.0 && std::fabs(g_ui.plotPanX) < 1e-6) {
            xmax = full_max;
            xmin = std::max(full_min, xmax - vis_span);
        } else {
            double max_pan = std::max(0.0, full_span - vis_span);
            g_ui.plotPanX = std::clamp(g_ui.plotPanX, 0.0, max_pan);
            xmin = full_min + g_ui.plotPanX;
            xmax = xmin + vis_span;
        }
    } else {
        vis_span = std::min(full_span, full_span / std::max(1.0, g_ui.plotZoomX));
        g_ui.plotPanX = std::clamp(g_ui.plotPanX, 0.0, std::max(0.0, full_span - vis_span));
        xmin = full_min + g_ui.plotPanX;
        xmax = xmin + vis_span;
    }

    double ymin = 0.0, ymax = 0.0;
    bool has_vis = false;
    for (std::size_t i = 0; i < xs.size(); ++i) {
        if (xs[i] < xmin || xs[i] > xmax) continue;
        if (!has_vis) { ymin = ymax = ys[i]; has_vis = true; }
        else { ymin = std::min(ymin, ys[i]); ymax = std::max(ymax, ys[i]); }
    }
    if (!has_vis) { ymin = *std::min_element(ys.begin(), ys.end()); ymax = *std::max_element(ys.begin(), ys.end()); }
    if (g_ui.plotMode != PLOT_TIME) ymin = 0.0;
    else { double my = std::max(std::fabs(ymin), std::fabs(ymax)); ymin = -my * 1.15; ymax = my * 1.15; }
    if (y_alarm > ymax) ymax = y_alarm * 1.15;
    if (ymax <= ymin) ymax = ymin + 1.0;

    SolidBrush pbg(pal::SurfaceAlt); g.FillRectangle(&pbg, px, py, pw, ph);
    Pen gridPen(pal::Border, 1.0f);
    for (int i = 0; i <= 4; ++i) {
        REAL gy = py + ph - (ph * i) / 4.0f;
        g.DrawLine(&gridPen, px, gy, px + pw, gy);
        draw_text(g, fmt_d(ymin + (ymax - ymin) * i / 4.0, 2), fLbl, RectF(rc.X + 4, gy - 9, px - rc.X - 10, 18), pal::TextMuted, StringAlignmentFar);
        REAL gx = px + (pw * i) / 4.0f;
        g.DrawLine(&gridPen, gx, py, gx, py + ph);
        draw_text(g, fmt_d(xmin + (xmax - xmin) * i / 4.0, 2), fLbl, RectF(gx - 34, py + ph + 4, 68, 18), pal::TextMuted, StringAlignmentCenter);
    }
    if (y_warn > 0.0) { REAL wy = py + ph - static_cast<REAL>(((y_warn - ymin) / (ymax - ymin)) * ph); Pen wp(pal::ZoneB, 1.6f); wp.SetDashStyle(DashStyleDash); g.DrawLine(&wp, px, wy, px + pw, wy); }
    if (y_alarm > 0.0) { REAL ay = py + ph - static_cast<REAL>(((y_alarm - ymin) / (ymax - ymin)) * ph); Pen ap(pal::ZoneD, 1.6f); ap.SetDashStyle(DashStyleDash); g.DrawLine(&ap, px, ay, px + pw, ay); }

    std::vector<PointF> pts; pts.reserve(xs.size() + 2);
    for (std::size_t i = 0; i < xs.size(); ++i) {
        if (xs[i] < xmin || xs[i] > xmax) continue;
        pts.emplace_back(px + static_cast<REAL>(((xs[i] - xmin) / (xmax - xmin)) * pw),
                         py + ph - static_cast<REAL>(((ys[i] - ymin) / (ymax - ymin)) * ph));
    }
    g.SetClip(RectF(px, py, pw, ph));
    if (pts.size() >= 2) {
        if (g_ui.plotMode == PLOT_VEL && g_ui.state.prev_sensor == key && g_ui.state.prev_freqs.size() == g_ui.state.prev_amps_vel.size() && g_ui.state.prev_freqs.size() >= 2) {
            std::vector<PointF> ppts;
            for (std::size_t i = 0; i < g_ui.state.prev_freqs.size(); ++i) {
                double fx = g_ui.state.prev_freqs[i];
                if (fx < xmin || fx > xmax) continue;
                ppts.emplace_back(px + static_cast<REAL>(((fx - xmin) / (xmax - xmin)) * pw),
                                  py + ph - static_cast<REAL>(((g_ui.state.prev_amps_vel[i] - ymin) / (ymax - ymin)) * ph));
            }
            if (ppts.size() >= 2) {
                Pen prevPen(Color(150, 148, 163, 184), 1.5f);
                prevPen.SetDashStyle(DashStyleDot);
                g.DrawLines(&prevPen, ppts.data(), static_cast<INT>(ppts.size()));
            }
        }
        if (g_ui.plotMode != PLOT_TIME) {
            std::vector<PointF> area = pts; area.emplace_back(pts.back().X, py + ph); area.emplace_back(pts.front().X, py + ph);
            LinearGradientBrush areaBr(PointF(px, py), PointF(px, py + ph), Color(75, 2, 132, 199), Color(8, 2, 132, 199));
            g.FillPolygon(&areaBr, area.data(), static_cast<INT>(area.size()));
        }
        Pen curvePen(pal::Accent, 2.2f); g.DrawLines(&curvePen, pts.data(), static_cast<INT>(pts.size()));
    }
    g.ResetClip();
    draw_text(g, xlabel, fLbl, RectF(px, py + ph + 22, pw, 18), pal::TextMuted, StringAlignmentCenter);
    draw_text(g, ylabel, fLbl, RectF(px + 6, py + 4, 240, 18), pal::TextMuted, StringAlignmentNear);
}

} // namespace azp_ui