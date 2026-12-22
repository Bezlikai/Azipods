#include "ui_theme.hpp"

#include <algorithm>
#include <cmath>

namespace azp_ui {

void draw_azipod_side_cutaway(Gdiplus::Graphics& g, Gdiplus::REAL x, Gdiplus::REAL y,
                              Gdiplus::REAL w, Gdiplus::REAL h,
                              const std::wstring& side_title,
                              const azp::AuxTelemetry& aux,
                              const std::string& z1, const std::string& z2,
                              const std::string& z3, const std::string& z4,
                              double anim_phase, float scale,
                              bool is_stbd, int highlight_node,
                              const std::wstring& highlight_label) {
    using namespace Gdiplus;
    fill_card(g, x, y, w, h, 12.0f * scale, true);

    REAL water_y = y + h * 0.30f;
    Color waterTop = is_stbd ? Color(220, 248, 242) : Color(224, 242, 254);
    Color waterBot = is_stbd ? Color(178, 232, 224) : Color(186, 230, 253);
    LinearGradientBrush waterBr(PointF(x, water_y), PointF(x, y + h), waterTop, waterBot);
    GraphicsPath wp;
    add_round_rect(wp, x + 2.0f, water_y, w - 4.0f, y + h - water_y - 2.0f, 10.0f * scale);
    g.FillPath(&waterBr, &wp);

    Pen wavePen(is_stbd ? Color(94, 200, 185) : Color(125, 211, 252), 2.0f);
    for (REAL wx = x + 6.0f; wx < x + w - 12.0f; wx += 14.0f) {
        double ph = (wx * 0.06) + (is_stbd ? -anim_phase * 2.0 : anim_phase * 2.0);
        REAL dy = static_cast<REAL>(std::sin(ph) * 2.5);
        g.DrawLine(&wavePen, wx, water_y + dy, wx + 12.0f, water_y - dy);
    }

    Font fTitle(L"Segoe UI", 13.0f * scale, FontStyleBold, UnitPixel);
    Font fSmall(L"Segoe UI", 10.0f * scale, FontStyleBold, UnitPixel);
    Font fTiny(L"Segoe UI", 9.5f * scale, FontStyleRegular, UnitPixel);
    Color navCol = is_stbd ? Color(16, 185, 129) : Color(239, 68, 68);
    SolidBrush navDot(navCol);
    g.FillEllipse(&navDot, x + 14.0f * scale, y + 13.0f * scale, 10.0f * scale, 10.0f * scale);
    draw_text(g, side_title, fTitle, RectF(x + 29.0f * scale, y + 8.0f * scale, w - 175.0f * scale, 22.0f * scale), pal::HeaderDark);
    draw_pill(g, x + w - 148.0f * scale, y + 8.0f * scale, 134.0f * scale, 20.0f * scale,
              fmt_d(aux.rpm, 0) + L" RPM • " + fmt_d(aux.azimuth_deg, 0) + L"°",
              is_stbd ? Color(209, 250, 229) : Color(254, 226, 226),
              is_stbd ? Color(5, 150, 105) : Color(185, 28, 28), 10.0f * scale);

    REAL cx = x + w * 0.50f;
    REAL pod_y = y + h * 0.63f;
    REAL pod_len = std::min(w * 0.50f, 195.0f * scale);
    REAL pod_h = std::min(h * 0.23f, 52.0f * scale);
    REAL dir = is_stbd ? -1.0f : 1.0f;

    LinearGradientBrush hullBr(PointF(cx, water_y - 36.0f * scale), PointF(cx, water_y + 4.0f),
                               is_stbd ? Color(45, 62, 68) : Color(51, 65, 85), Color(30, 41, 59));
    REAL hw = w * 0.72f;
    GraphicsPath hp;
    PointF hullPts[4] = {
        PointF(cx - hw * 0.52f, water_y - 34.0f * scale),
        PointF(cx + hw * 0.52f, water_y - 34.0f * scale),
        PointF(cx + hw * 0.44f, water_y + 2.0f),
        PointF(cx - hw * 0.44f, water_y + 2.0f)
    };
    hp.AddPolygon(hullPts, 4);
    g.FillPath(&hullBr, &hp);
    Pen stripePen(navCol, 3.0f * scale);
    g.DrawLine(&stripePen, cx - hw * 0.44f, water_y - 2.0f * scale, cx + hw * 0.44f, water_y - 2.0f * scale);
    draw_text(g, is_stbd ? L"ПРАВЫЙ БОРТ (STBD) — ЗЕЛЁНЫЙ ОГОНЬ" : L"ЛЕВЫЙ БОРТ (PORT) — КРАСНЫЙ ОГОНЬ",
              fTiny, RectF(cx - hw * 0.42f, water_y - 28.0f * scale, hw * 0.84f, 18.0f * scale),
              Color(226, 232, 240), StringAlignmentCenter, StringAlignmentCenter);

    REAL strut_w = pod_len * 0.28f;
    PointF strutPts[4] = {
        PointF(cx - strut_w * 0.62f, water_y + 1.0f),
        PointF(cx + strut_w * 0.62f, water_y + 1.0f),
        PointF(cx + strut_w * 0.48f, pod_y - pod_h * 0.40f),
        PointF(cx - strut_w * 0.48f, pod_y - pod_h * 0.40f)
    };
    Color podTop = is_stbd ? Color(13, 148, 136) : Color(2, 132, 199);
    Color podBot = is_stbd ? Color(15, 55, 62) : Color(15, 41, 66);
    LinearGradientBrush strutBr(PointF(cx - strut_w, pod_y), PointF(cx + strut_w, pod_y), podBot, podTop);
    g.FillPolygon(&strutBr, strutPts, 4);
    Pen strutEdge(Color(10, 25, 47), 1.4f);
    g.DrawPolygon(&strutEdge, strutPts, 4);

    LinearGradientBrush podBr(PointF(cx, pod_y - pod_h * 0.55f), PointF(cx, pod_y + pod_h * 0.55f), podTop, podBot);
    GraphicsPath pp;
    add_round_rect(pp, cx - pod_len * 0.50f, pod_y - pod_h * 0.50f, pod_len, pod_h, pod_h * 0.48f);
    g.FillPath(&podBr, &pp);
    Pen podEdge(Color(12, 74, 110), 1.5f);
    g.DrawPath(&podEdge, &pp);

    Pen hiPen(Color(95, 255, 255, 255), 3.0f);
    g.DrawLine(&hiPen, cx - pod_len * 0.34f, pod_y - pod_h * 0.25f, cx + pod_len * 0.34f, pod_y - pod_h * 0.25f);
    fill_round_rect(g, cx - pod_len * 0.28f, pod_y - pod_h * 0.14f, pod_len * 0.56f, pod_h * 0.28f, 4.0f, Color(241, 245, 249), nullptr);
    Pen shaftPen(Color(71, 85, 105), 3.0f);
    g.DrawLine(&shaftPen, cx - pod_len * 0.46f, pod_y, cx + pod_len * 0.46f, pod_y);

    REAL prop_x = cx - dir * pod_len * 0.53f;
    REAL blade_r = pod_h * 0.88f;
    SolidBrush bladeBr(is_stbd ? Color(180, 130, 35) : Color(217, 119, 6));
    Pen bladeEdge(Color(120, 64, 14), 1.2f);
    for (int i = 0; i < 4; ++i) {
        double ph = (is_stbd ? -anim_phase : anim_phase) * 5.0 + i * 1.5707963;
        REAL bh = static_cast<REAL>(std::cos(ph) * blade_r);
        REAL bw = 7.5f * scale;
        if (std::fabs(bh) < 4.0f) continue;
        RectF br(prop_x - bw * 0.5f, (bh >= 0 ? pod_y - bh : pod_y), bw, std::fabs(bh));
        g.FillEllipse(&bladeBr, br);
        g.DrawEllipse(&bladeEdge, br);
    }
    SolidBrush hubBr(Color(146, 64, 14));
    g.FillEllipse(&hubBr, prop_x - 8.0f * scale, pod_y - 8.0f * scale, 16.0f * scale, 16.0f * scale);

    Pen wakePen(Color(145, 255, 255, 255), 1.6f);
    for (int i = 0; i < 3; ++i) {
        REAL wy = pod_y + (i - 1) * pod_h * 0.42f;
        REAL shift = static_cast<REAL>(std::fmod(anim_phase * 28.0 + i * 9.0, 22.0));
        REAL wx0 = cx + dir * (pod_len * 0.54f + shift);
        g.DrawLine(&wakePen, wx0, wy, wx0 + dir * 16.0f * scale, wy);
    }

    auto draw_node = [&](int idx, REAL nx, REAL ny, const std::string& z, const std::wstring& lbl, REAL ly_off) {
        bool sel = (idx == highlight_node);
        Color c = zone_col(z);
        if (sel) {
            REAL pulse = static_cast<REAL>(15.0 + std::sin(anim_phase * 6.0) * 3.5) * scale;
            SolidBrush pulseBr(Color(110, 2, 132, 199));
            g.FillEllipse(&pulseBr, nx - pulse, ny - pulse, pulse * 2.0f, pulse * 2.0f);
            Pen selRing(Color(255, 255, 255), 2.5f);
            g.DrawEllipse(&selRing, nx - pulse + 2, ny - pulse + 2, (pulse - 2) * 2.0f, (pulse - 2) * 2.0f);
        }
        SolidBrush halo(Color(sel ? 140 : 80, c.GetR(), c.GetG(), c.GetB()));
        g.FillEllipse(&halo, nx - 11.0f * scale, ny - 11.0f * scale, 22.0f * scale, 22.0f * scale);
        SolidBrush dot(sel ? Color(2, 132, 199) : c);
        g.FillEllipse(&dot, nx - 6.0f * scale, ny - 6.0f * scale, 12.0f * scale, 12.0f * scale);
        Pen ring(Color(255, 255, 255), sel ? 2.4f : 1.8f);
        g.DrawEllipse(&ring, nx - 6.0f * scale, ny - 6.0f * scale, 12.0f * scale, 12.0f * scale);
        draw_text(g, lbl, fSmall, RectF(nx - 28.0f * scale, ny + ly_off, 56.0f * scale, 15.0f * scale),
                  sel ? pal::Accent : pal::HeaderDark, StringAlignmentCenter, StringAlignmentCenter);
        if (sel && !highlight_label.empty()) {
            draw_pill(g, x + 12.0f * scale, y + h - 26.0f * scale, w - 24.0f * scale, 20.0f * scale,
                      L"● " + highlight_label, Color(224, 242, 254), pal::HeaderDark, 10.0f * scale);
        }
    };
    draw_node(0, cx + dir * pod_len * 0.28f, pod_y, z1, L"Q1 NDE", pod_h * 0.55f);
    draw_node(1, cx - dir * pod_len * 0.24f, pod_y, z2, L"Q2 DE", pod_h * 0.55f);
    draw_node(2, cx + dir * pod_len * 0.08f, pod_y - pod_h * 0.44f, z3, L"Q3 Ось", -26.0f * scale);
    draw_node(3, cx - dir * pod_len * 0.36f, pod_y - pod_h * 0.02f, z4, L"Q4 DE2", -pod_h * 0.78f);
}

void draw_azipod_top_compass(Gdiplus::Graphics& g, Gdiplus::REAL cx, Gdiplus::REAL cy,
                             Gdiplus::REAL rad, const std::wstring& title,
                             const azp::AuxTelemetry& aux,
                             const std::string& worst_zone, double rms_vel,
                             double health_pct, float scale) {
    using namespace Gdiplus;
    Color zc = zone_col(worst_zone);
    Color zbg = zone_soft_col(worst_zone);

    SolidBrush dialBg(Color(248, 250, 252));
    g.FillEllipse(&dialBg, cx - rad, cy - rad, rad * 2.0f, rad * 2.0f);
    Pen dialRim(pal::BorderStrong, 2.0f);
    g.DrawEllipse(&dialRim, cx - rad, cy - rad, rad * 2.0f, rad * 2.0f);

    Pen tickMinor(pal::Border, 1.0f);
    Pen tickMajor(pal::TextMuted, 1.8f);
    for (int deg = 0; deg < 360; deg += 15) {
        double a = (deg - 90.0) * 3.14159265358979 / 180.0;
        bool maj = (deg % 90 == 0);
        REAL r0 = rad * (maj ? 0.80f : 0.88f);
        REAL r1 = rad * 0.96f;
        g.DrawLine(maj ? &tickMajor : &tickMinor,
                   cx + static_cast<REAL>(std::cos(a) * r0),
                   cy + static_cast<REAL>(std::sin(a) * r0),
                   cx + static_cast<REAL>(std::cos(a) * r1),
                   cy + static_cast<REAL>(std::sin(a) * r1));
    }
    Font fDeg(L"Segoe UI", 9.5f * scale, FontStyleBold, UnitPixel);
    draw_text(g, L"0°", fDeg, RectF(cx - 14, cy - rad + 2, 28, 16), pal::TextMuted, StringAlignmentCenter);
    draw_text(g, L"180°", fDeg, RectF(cx - 18, cy + rad - 18, 36, 16), pal::TextMuted, StringAlignmentCenter);
    draw_text(g, L"90°", fDeg, RectF(cx + rad - 26, cy - 8, 24, 16), pal::TextMuted, StringAlignmentCenter);
    draw_text(g, L"270°", fDeg, RectF(cx - rad + 2, cy - 8, 30, 16), pal::TextMuted, StringAlignmentCenter);

    GraphicsState st = g.Save();
    g.TranslateTransform(cx, cy);
    g.RotateTransform(static_cast<REAL>(aux.azimuth_deg));
    PointF conePts[3] = { PointF(0, rad * 0.25f), PointF(-rad * 0.28f, rad * 0.78f), PointF(rad * 0.28f, rad * 0.78f) };
    LinearGradientBrush coneBr(PointF(0, rad * 0.25f), PointF(0, rad * 0.78f),
                               Color(95, zc.GetR(), zc.GetG(), zc.GetB()), Color(0, zc.GetR(), zc.GetG(), zc.GetB()));
    g.FillPolygon(&coneBr, conePts, 3);
    fill_round_rect(g, -rad * 0.16f, -rad * 0.56f, rad * 0.32f, rad * 1.02f, rad * 0.15f, zc, &pal::HeaderDark, 1.5f);
    fill_round_rect(g, -rad * 0.36f, -rad * 0.62f, rad * 0.72f, rad * 0.09f, 4.0f, Color(217, 119, 6), &pal::HeaderDark, 1.0f);
    SolidBrush hub(pal::HeaderDark);
    g.FillEllipse(&hub, -rad * 0.10f, -rad * 0.10f, rad * 0.20f, rad * 0.20f);
    g.Restore(st);

    Font fTitle(L"Segoe UI", 13.0f * scale, FontStyleBold, UnitPixel);
    Font fSub(L"Segoe UI", 11.0f * scale, FontStyleRegular, UnitPixel);
    draw_text(g, title, fTitle, RectF(cx - rad - 30, cy + rad + 8, rad * 2 + 60, 22), pal::HeaderDark, StringAlignmentCenter);
    draw_pill(g, cx - 54.0f * scale, cy + rad + 32, 108.0f * scale, 20.0f * scale,
              L"ЗОНА " + u8w(worst_zone) + L" • " + fmt_d(rms_vel, 2), zbg, zc, 10.5f * scale);
    draw_text(g, L"Угол " + fmt_d(aux.azimuth_deg, 1) + L"°  |  " + fmt_d(aux.rpm, 0) + L" RPM  |  HP " + fmt_d(health_pct, 0) + L"%",
              fSub, RectF(cx - rad - 40, cy + rad + 56, rad * 2 + 80, 18), pal::TextMuted, StringAlignmentCenter);
}
} // namespace azp_ui
