#include "ui_state.hpp"
#include "ui_theme.hpp"

#include <algorithm>
#include <cmath>

namespace azp_ui {

static std::string worst_zone_for(const std::vector<const char*>& keys) {
    auto rank = [](const std::string& z) { return z == "D" ? 3 : z == "C" ? 2 : z == "B" ? 1 : 0; };
    std::string best = "A";
    for (const char* k : keys) {
        auto it = g_ui.state.diagnostics.find(k);
        if (it != g_ui.state.diagnostics.end() && rank(it->second.iso_zone) > rank(best)) {
            best = it->second.iso_zone;
        }
    }
    return best;
}

void render_monitoring_tab(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, float scale, double anim_phase) {
    using namespace Gdiplus;
    REAL gap = 12.0f * scale;
    REAL kpi_h = 74.0f * scale;
    REAL kpi_w = (rc.Width - 3.0f * gap) / 4.0f;

    std::string wz = worst_zone_for({"sensor_1","sensor_2","sensor_3","sensor_4","sensor_5","sensor_6","sensor_7","sensor_8","sensor_9"});
    double sum_vel = 0.0; int cnt = 0; double min_hi = 100.0;
    for (const char* ck : svg::kSensorKeys) {
        if (g_ui.state.diagnostics.count(ck)) { sum_vel += g_ui.state.diagnostics.at(ck).rms_vel_mms; cnt++; }
        if (g_ui.state.predictions.count(ck)) min_hi = std::min(min_hi, g_ui.state.predictions.at(ck).health_index);
    }
    double avg_vel = cnt > 0 ? sum_vel / cnt : 0.0;

    draw_kpi_card(g, rc.X, rc.Y, kpi_w, kpi_h,
                  L"СОСТОЯНИЕ ПО РМРС / ISO", L"ЗОНА " + u8w(wz) + L" — " + zone_name_ru(wz),
                  L"Вода: " + u8w(azp::sea_condition_label(g_ui.state.sea)), zone_col(wz), scale);
    draw_kpi_card(g, rc.X + (kpi_w + gap), rc.Y, kpi_w, kpi_h,
                  L"СРЕДНЕЕ СКЗ (9 ДАТЧИКОВ)", fmt_d(avg_vel, 2) + L" мм/с",
                  L"Ресурс узлов: " + fmt_d(min_hi, 1) + L" %", pal::Accent, scale);
    draw_kpi_card(g, rc.X + 2.0f * (kpi_w + gap), rc.Y, kpi_w, kpi_h,
                  L"МАСЛО ВРК (ЛБ / ПрБ)", fmt_d(g_ui.state.port_aux.oil_temp_c, 0) + L"° / " + fmt_d(g_ui.state.stbd_aux.oil_temp_c, 0) + L"° C",
                  L"Железо Fe: " + fmt_d(g_ui.state.port_aux.oil_iron_ppm, 0) + L" / " + fmt_d(g_ui.state.stbd_aux.oil_iron_ppm, 0) + L" ppm",
                  (g_ui.state.port_aux.oil_temp_c > 70 || g_ui.state.stbd_aux.oil_temp_c > 70) ? pal::ZoneC : pal::ZoneA, scale);
    draw_kpi_card(g, rc.X + 3.0f * (kpi_w + gap), rc.Y, kpi_w, kpi_h,
                  L"БОРТОВОЙ ЖУРНАЛ / БЕРЕГ", std::to_wstring(g_ui.state.total_saved_on_vessel) + L" / " + std::to_wstring(g_ui.state.total_sent_to_shore),
                  L"Записей в архиве: " + std::to_wstring(g_ui.state.archive_files.size()), pal::HeaderMid, scale);

    REAL art_y = rc.Y + kpi_h + gap;
    REAL art_h = std::min(rc.Height * 0.36f, 210.0f * scale);
    REAL art_w = (rc.Width - gap) * 0.5f;
    auto zof = [](const char* k) { return g_ui.state.diagnostics.count(k) ? g_ui.state.diagnostics.at(k).iso_zone : std::string("A"); };
    int active_idx = -1;
    for (int i = 0; i < 9; ++i) {
        if (g_ui.state.active_sensor == svg::kSensorKeys[i]) { active_idx = i; break; }
    }
    int port_hi = (active_idx >= 0 && active_idx < 4) ? active_idx : -1;
    int stbd_hi = (active_idx >= 4 && active_idx < 8) ? (active_idx - 4) : -1;
    std::wstring sel_lbl = (active_idx >= 0)
        ? (L"Д" + std::to_wstring(active_idx + 1) + L": " + u8w(g_ui.state.cfg.get_sensor_name(g_ui.state.active_sensor)))
        : L"";
    draw_azipod_side_cutaway(g, rc.X, art_y, art_w, art_h, L"ВРК ЛБ (PORT) — Левый борт",
                             g_ui.state.port_aux, zof("sensor_1"), zof("sensor_2"), zof("sensor_3"), zof("sensor_4"),
                             anim_phase, scale, false, port_hi, sel_lbl);
    draw_azipod_side_cutaway(g, rc.X + art_w + gap, art_y, art_w, art_h, L"ВРК ПрБ (STBD) — Правый борт",
                             g_ui.state.stbd_aux, zof("sensor_5"), zof("sensor_6"), zof("sensor_7"), zof("sensor_8"),
                             anim_phase + 0.7, scale, true, stbd_hi, sel_lbl);

    REAL tbl_y = art_y + art_h + gap;
    REAL tbl_h = (rc.Y + rc.Height) - tbl_y;
    fill_card(g, rc.X, tbl_y, rc.Width, tbl_h, 12.0f * scale, true);
    REAL hdr_h = 30.0f * scale;
    Font fHdr(L"Segoe UI", 10.5f * scale, FontStyleBold, UnitPixel);
    Font fRow(L"Segoe UI", 11.5f * scale, FontStyleRegular, UnitPixel);
    Font fRowB(L"Segoe UI", 11.5f * scale, FontStyleBold, UnitPixel);
    fill_round_rect(g, rc.X + 1.0f, tbl_y + 1.0f, rc.Width - 2.0f, hdr_h, 10.0f * scale, pal::SurfaceAlt, nullptr);
    REAL x0 = rc.X + 14.0f * scale;
    REAL cw = rc.Width - 28.0f * scale;
    draw_text(g, L"КАНАЛ", fHdr, RectF(x0, tbl_y, cw * 0.14f, hdr_h), pal::TextMuted);
    draw_text(g, L"СКЗ, мм/с", fHdr, RectF(x0 + cw * 0.14f, tbl_y, cw * 0.10f, hdr_h), pal::TextMuted);
    draw_text(g, L"ЗОНА", fHdr, RectF(x0 + cw * 0.24f, tbl_y, cw * 0.09f, hdr_h), pal::TextMuted);
    draw_text(g, L"ЭКСЦ.", fHdr, RectF(x0 + cw * 0.33f, tbl_y, cw * 0.08f, hdr_h), pal::TextMuted);
    draw_text(g, L"ЗДОРОВЬЕ", fHdr, RectF(x0 + cw * 0.41f, tbl_y, cw * 0.15f, hdr_h), pal::TextMuted);
    draw_text(g, L"RUL, ч", fHdr, RectF(x0 + cw * 0.56f, tbl_y, cw * 0.08f, hdr_h), pal::TextMuted);
    draw_text(g, L"ДИАГНОЗ", fHdr, RectF(x0 + cw * 0.64f, tbl_y, cw * 0.36f, hdr_h), pal::TextMuted);

    REAL row_h = std::max(22.0f * scale, (tbl_h - hdr_h - 8.0f) / 9.0f);
    for (int i = 0; i < 9; ++i) {
        std::string key = svg::kSensorKeys[i];
        if (!g_ui.state.diagnostics.count(key)) continue;
        const auto& d = g_ui.state.diagnostics.at(key);
        double hi = g_ui.state.predictions.count(key) ? g_ui.state.predictions.at(key).health_index : 100.0;
        std::wstring rul = (g_ui.state.predictions.count(key) && g_ui.state.predictions.at(key).rul_hours.has_value())
            ? fmt_d(*g_ui.state.predictions.at(key).rul_hours, 0) + L" ч" : L"—";
        REAL ry = tbl_y + hdr_h + i * row_h;
        if (key == g_ui.state.active_sensor) {
            SolidBrush sel(pal::AccentSoft); g.FillRectangle(&sel, x0 - 10, ry, cw + 20, row_h);
        } else if (i % 2 == 1) {
            SolidBrush alt(pal::SurfaceAlt); g.FillRectangle(&alt, x0 - 10, ry, cw + 20, row_h);
        }
        Color zc = zone_col(d.iso_zone);
        draw_text(g, L"Д" + std::to_wstring(i + 1) + L"  " + u8w(key), fRowB, RectF(x0, ry, cw * 0.14f, row_h), pal::Text);
        draw_text(g, fmt_d(d.rms_vel_mms, 2), fRowB, RectF(x0 + cw * 0.14f, ry, cw * 0.10f, row_h), pal::Text);
        draw_pill(g, x0 + cw * 0.24f, ry + (row_h - 18.0f * scale) * 0.5f, 54.0f * scale, 18.0f * scale,
                  u8w(d.iso_zone), zone_soft_col(d.iso_zone), zc, 10.0f * scale);
        draw_text(g, fmt_d(d.kurtosis_val, 2), fRow, RectF(x0 + cw * 0.33f, ry, cw * 0.08f, row_h), pal::TextMuted);
        draw_progress_bar(g, x0 + cw * 0.41f, ry + (row_h - 8.0f * scale) * 0.5f, cw * 0.10f, 8.0f * scale, hi / 100.0, zc);
        draw_text(g, fmt_d(hi, 0) + L"%", fRowB, RectF(x0 + cw * 0.515f, ry, cw * 0.045f, row_h), pal::Text);
        draw_text(g, rul, fRow, RectF(x0 + cw * 0.56f, ry, cw * 0.08f, row_h), pal::TextMuted);
        draw_text(g, u8w(d.dominant_fault), fRow, RectF(x0 + cw * 0.64f, ry, cw * 0.36f, row_h), pal::Text);
    }
}


void render_sensors_tab(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, float scale, double anim_phase) {
    using namespace Gdiplus;
    const std::string& key = g_ui.state.active_sensor;
    const auto& aux = g_ui.state.aux_for_sensor(key);
    REAL gap = 12.0f * scale;

    // Parameter metric cards row
    REAL card_h = 82.0f * scale;
    REAL card_w = (rc.Width - 4.0f * gap) / 5.0f;
    draw_kpi_card(g, rc.X, rc.Y, card_w, card_h, L"ОБОРОТЫ (RPM)", fmt_d(aux.rpm, 1), L"Номинал 150–210", pal::Accent, scale);
    draw_kpi_card(g, rc.X + (card_w + gap), rc.Y, card_w, card_h, L"УГОЛ ВРК (°)", fmt_d(aux.azimuth_deg, 1) + L"°", L"Диапазон ±180°", pal::HeaderMid, scale);
    draw_kpi_card(g, rc.X + 2.0f * (card_w + gap), rc.Y, card_w, card_h, L"ТЕМП. МАСЛА", fmt_d(aux.oil_temp_c, 1) + L" °C", L"Порог > 70 °C", aux.oil_temp_c > 70 ? pal::ZoneD : (aux.oil_temp_c > 58 ? pal::ZoneB : pal::ZoneA), scale);
    draw_kpi_card(g, rc.X + 3.0f * (card_w + gap), rc.Y, card_w, card_h, L"ЖЕЛЕЗО (Fe)", fmt_d(aux.oil_iron_ppm, 0) + L" ppm", L"Порог > 60 ppm", aux.oil_iron_ppm > 60 ? pal::ZoneD : (aux.oil_iron_ppm > 25 ? pal::ZoneB : pal::ZoneA), scale);
    draw_kpi_card(g, rc.X + 4.0f * (card_w + gap), rc.Y, card_w, card_h, L"ВОДА (H2O)", fmt_d(aux.oil_water_ppm, 0) + L" ppm", L"Порог > 400 ppm", aux.oil_water_ppm > 400 ? pal::ZoneD : (aux.oil_water_ppm > 180 ? pal::ZoneB : pal::ZoneA), scale);

    // Active sensor cutaway & diagnostics panel
    REAL mid_y = rc.Y + card_h + gap;
    REAL mid_h = std::min(rc.Height * 0.44f, 250.0f * scale);
    REAL left_w = rc.Width * 0.46f;
    auto zof = [](const char* k) { return g_ui.state.diagnostics.count(k) ? g_ui.state.diagnostics.at(k).iso_zone : std::string("A"); };
    bool stbd = (key == "sensor_5" || key == "sensor_6" || key == "sensor_7" || key == "sensor_8");
    int active_idx = -1;
    for (int i = 0; i < 9; ++i) {
        if (key == svg::kSensorKeys[i]) { active_idx = i; break; }
    }
    int hi_node = stbd ? (active_idx - 4) : (active_idx < 4 ? active_idx : -1);
    std::wstring sel_lbl = (active_idx >= 0)
        ? (L"Д" + std::to_wstring(active_idx + 1) + L": " + u8w(g_ui.state.cfg.get_sensor_name(key)))
        : L"";
    draw_azipod_side_cutaway(g, rc.X, mid_y, left_w, mid_h,
                             stbd ? L"Выбран: STBD (Правый борт)" : L"Выбран: PORT (Левый борт)",
                             aux, zof(stbd ? "sensor_5" : "sensor_1"), zof(stbd ? "sensor_6" : "sensor_2"),
                             zof(stbd ? "sensor_7" : "sensor_3"), zof(stbd ? "sensor_8" : "sensor_4"),
                             anim_phase, scale, stbd, hi_node, sel_lbl);

    REAL rx = rc.X + left_w + gap;
    REAL rw = rc.Width - left_w - gap;
    fill_card(g, rx, mid_y, rw, mid_h, 12.0f * scale, true);
    Font fT(L"Segoe UI", 14.0f * scale, FontStyleBold, UnitPixel);
    Font fB(L"Segoe UI", 12.0f * scale, FontStyleBold, UnitPixel);
    Font fR(L"Segoe UI", 11.5f * scale, FontStyleRegular, UnitPixel);
    draw_text(g, u8w(key) + L" — " + u8w(g_ui.state.cfg.get_sensor_name(key)), fT,
              RectF(rx + 16 * scale, mid_y + 12 * scale, rw - 32 * scale, 26 * scale), pal::HeaderDark);
    if (g_ui.state.diagnostics.count(key)) {
        const auto& d = g_ui.state.diagnostics.at(key);
        draw_pill(g, rx + 16 * scale, mid_y + 42 * scale, 130 * scale, 22 * scale,
                  L"ЗОНА " + u8w(d.iso_zone) + L" — " + zone_name_ru(d.iso_zone),
                  zone_soft_col(d.iso_zone), zone_col(d.iso_zone), 11.0f * scale);
        std::wstring m1 = L"СКЗ: " + fmt_d(d.rms_vel_mms, 2) + L" мм/с   |   Ускорение: " + fmt_d(d.rms_acc_ms2, 2) +
                          L" м/с²   |   Эксцесс: " + fmt_d(d.kurtosis_val, 2) + L"   |   Пик-ф.: " + fmt_d(d.crest_factor, 2);
        draw_text(g, m1, fB, RectF(rx + 16 * scale, mid_y + 76 * scale, rw - 32 * scale, 22 * scale), pal::Text);
        std::wstring m2 = L"Пороги ISO A/B/C: " + fmt_d(d.iso_zone_thresholds.a_max, 2) + L" / " +
                          fmt_d(d.iso_zone_thresholds.b_max, 2) + L" / " + fmt_d(d.iso_zone_thresholds.c_max, 2) + L" мм/с";
        draw_text(g, m2, fR, RectF(rx + 16 * scale, mid_y + 100 * scale, rw - 32 * scale, 20 * scale), pal::TextMuted);
        std::wstring m3 = L"1X=" + fmt_d(d.amp_1x, 2) + L"  |  2X=" + fmt_d(d.amp_2x, 2) +
                          L"  |  BFF=" + fmt_d(d.amp_bff, 2) + L"  |  BPFO=" + fmt_d(d.env_bpfo, 2) + L"  |  BPFI=" + fmt_d(d.env_bpfi, 2);
        draw_text(g, m3, fR, RectF(rx + 16 * scale, mid_y + 122 * scale, rw - 32 * scale, 20 * scale), pal::TextMuted);
        draw_text(g, L"Диагноз: " + u8w(d.dominant_fault), fB, RectF(rx + 16 * scale, mid_y + 150 * scale, rw - 32 * scale, 24 * scale), pal::HeaderDark);
        std::wstring recs;
        for (const auto& r : d.recommendations) recs += L"• " + u8w(r) + L"\n";
        draw_text(g, recs, fR, RectF(rx + 16 * scale, mid_y + 178 * scale, rw - 32 * scale, mid_h - 188 * scale), pal::TextMuted, StringAlignmentNear, StringAlignmentNear, true);
    }

    // Bottom card: 10-second burst summary
    REAL bot_y = mid_y + mid_h + gap;
    REAL bot_h = (rc.Y + rc.Height) - bot_y;
    fill_card(g, rc.X, bot_y, rc.Width, bot_h, 12.0f * scale, true);
    if (g_ui.state.last_burst.valid) {
        const auto& b = g_ui.state.last_burst;
        draw_text(g, L"Последний 10-секундный замер (10 отсчётов, ср / мин / макс) — " + u8w(b.sensor_key), fB,
                  RectF(rc.X + 16 * scale, bot_y + 10 * scale, rc.Width - 32 * scale, 22 * scale), pal::HeaderDark);
        draw_text(g, u8w(b.summary_note), fR, RectF(rc.X + 16 * scale, bot_y + 34 * scale, rc.Width - 32 * scale, 22 * scale), pal::Text);
    } else {
        draw_text(g, L"Нажмите «Замер 10с (10 отсч.)» на верхней панели для расчёта среднего, минимума и максимума.", fR,
                  RectF(rc.X + 16 * scale, bot_y, rc.Width - 32 * scale, bot_h), pal::TextMuted, StringAlignmentCenter, StringAlignmentCenter);
    }
}

void render_thrusters_tab(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, float scale, double anim_phase) {
    using namespace Gdiplus;
    REAL gap = 14.0f * scale;
    REAL half_w = (rc.Width - gap) * 0.5f;
    auto zof = [](const char* k) { return g_ui.state.diagnostics.count(k) ? g_ui.state.diagnostics.at(k).iso_zone : std::string("A"); };
    auto vof = [](const char* k) { return g_ui.state.diagnostics.count(k) ? g_ui.state.diagnostics.at(k).rms_vel_mms : 0.0; };
    auto hof = [](const char* k) { return g_ui.state.predictions.count(k) ? g_ui.state.predictions.at(k).health_index : 100.0; };

    int active_idx = -1;
    for (int i = 0; i < 9; ++i) {
        if (g_ui.state.active_sensor == svg::kSensorKeys[i]) { active_idx = i; break; }
    }
    int port_hi = (active_idx >= 0 && active_idx < 4) ? active_idx : -1;
    int stbd_hi = (active_idx >= 4 && active_idx < 8) ? (active_idx - 4) : -1;
    std::wstring sel_lbl = (active_idx >= 0)
        ? (L"Д" + std::to_wstring(active_idx + 1) + L": " + u8w(g_ui.state.cfg.get_sensor_name(g_ui.state.active_sensor)))
        : L"";

    // Top row: Detailed Azipod Side Cutaway Illustrations
    REAL cut_h = std::min(rc.Height * 0.44f, 255.0f * scale);
    draw_azipod_side_cutaway(g, rc.X, rc.Y, half_w, cut_h, L"ВРК ЛБ (PORT) — Разрез узла (70-Q1..Q4)",
                             g_ui.state.port_aux, zof("sensor_1"), zof("sensor_2"), zof("sensor_3"), zof("sensor_4"),
                             anim_phase, scale, false, port_hi, sel_lbl);
    draw_azipod_side_cutaway(g, rc.X + half_w + gap, rc.Y, half_w, cut_h, L"ВРК ПрБ (STBD) — Разрез узла (70-Q1..Q4)",
                             g_ui.state.stbd_aux, zof("sensor_5"), zof("sensor_6"), zof("sensor_7"), zof("sensor_8"),
                             anim_phase + 0.8, scale, true, stbd_hi, sel_lbl);

    // Bottom row: Compass Azimuth Dials (interactive drag-to-rotate!)
    REAL bot_y = rc.Y + cut_h + gap;
    REAL bot_h = (rc.Y + rc.Height) - bot_y;
    fill_card(g, rc.X, bot_y, half_w, bot_h, 12.0f * scale, true);
    fill_card(g, rc.X + half_w + gap, bot_y, half_w, bot_h, 12.0f * scale, true);
    REAL rad = std::max(46.0f * scale, std::min(half_w * 0.25f, bot_h * 0.30f));
    REAL cy = bot_y + rad + 22.0f * scale;
    g_ui.portCx = rc.X + half_w * 0.5f;
    g_ui.portCy = cy;
    g_ui.portRad = rad;
    g_ui.stbdCx = rc.X + half_w + gap + half_w * 0.5f;
    g_ui.stbdCy = cy;
    g_ui.stbdRad = rad;
    draw_azipod_top_compass(g, g_ui.portCx, g_ui.portCy, g_ui.portRad, L"Азимут PORT (тяни мышкой)",
                            g_ui.state.port_aux, zof("sensor_1"), vof("sensor_1"), hof("sensor_1"), scale);
    draw_azipod_top_compass(g, g_ui.stbdCx, g_ui.stbdCy, g_ui.stbdRad, L"Азимут STBD (тяни мышкой)",
                            g_ui.state.stbd_aux, zof("sensor_5"), vof("sensor_5"), hof("sensor_5"), scale);
}

void render_files_tab(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, float scale) {
    using namespace Gdiplus;
    fill_card(g, rc.X, rc.Y, rc.Width, rc.Height, 12.0f * scale, true);
    Font fT(L"Segoe UI", 14.0f * scale, FontStyleBold, UnitPixel);
    Font fB(L"Segoe UI", 11.0f * scale, FontStyleBold, UnitPixel);
    Font fR(L"Segoe UI", 11.0f * scale, FontStyleRegular, UnitPixel);
    draw_text(g, L"Структура файлов проекта (где и что лежит)", fT,
              RectF(rc.X + 18 * scale, rc.Y + 12 * scale, rc.Width - 36 * scale, 24 * scale), pal::HeaderDark);
    REAL y = rc.Y + 46 * scale;
    REAL row_h = 26.0f * scale;
    int max_rows = std::min<int>(static_cast<int>(g_ui.state.archive_files.size()), static_cast<int>((rc.Height - 60 * scale) / row_h));
    for (int i = 0; i < max_rows; ++i) {
        const auto& f = g_ui.state.archive_files[i];
        if (i % 2 == 1) { SolidBrush alt(pal::SurfaceAlt); g.FillRectangle(&alt, rc.X + 8, y, rc.Width - 16, row_h); }
        Color bg = (f.category == "shore_export") ? pal::ZoneASoft : (f.category == "vessel_archive" ? pal::AccentSoft : pal::SurfaceAlt);
        Color fg = (f.category == "shore_export") ? pal::ZoneA : (f.category == "vessel_archive" ? pal::Accent : pal::TextMuted);
        draw_pill(g, rc.X + 18 * scale, y + 3 * scale, 130 * scale, 20 * scale, u8w(f.status), bg, fg, 10.0f * scale);
        draw_text(g, u8w(f.filename), fB, RectF(rc.X + 160 * scale, y, rc.Width - 260 * scale, row_h), pal::Text);
        draw_text(g, fmt_d(f.size_bytes / 1024.0, 1) + L" КБ", fR, RectF(rc.X + rc.Width - 100 * scale, y, 82 * scale, row_h), pal::TextMuted, StringAlignmentFar);
        y += row_h;
    }
    if (g_ui.state.archive_files.empty()) {
        draw_text(g, L"Архив пуст. Нажмите «Сохранить на судне» или «Отправить на берег».", fR,
                  RectF(rc.X, rc.Y + 60, rc.Width, 30), pal::TextMuted, StringAlignmentCenter);
    }
}

void render_help_tab(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, float scale) {
    using namespace Gdiplus;
    Font fHero(L"Segoe UI", 16.0f * scale, FontStyleBold, UnitPixel);
    Font fSub(L"Segoe UI", 11.0f * scale, FontStyleRegular, UnitPixel);
    Font fCardT(L"Segoe UI", 12.5f * scale, FontStyleBold, UnitPixel);
    Font fBody(L"Segoe UI", 11.0f * scale, FontStyleRegular, UnitPixel);

    // Top banner card
    REAL ban_h = 64.0f * scale;
    LinearGradientBrush banBr(PointF(rc.X, rc.Y), PointF(rc.X + rc.Width, rc.Y), pal::HeaderDark, pal::HeaderMid);
    GraphicsPath bp; add_round_rect(bp, rc.X, rc.Y, rc.Width, ban_h, 12.0f * scale);
    g.FillPath(&banBr, &bp);
    draw_text(g, L"Руководство оператора AzipodGuard", fHero, RectF(rc.X + 20 * scale, rc.Y + 10 * scale, rc.Width - 200 * scale, 24 * scale), Color(255, 255, 255));
    draw_text(g, L"Краткая памятка по работе с мониторингом, графиками в реальном времени и сохранением данных", fSub, RectF(rc.X + 20 * scale, rc.Y + 35 * scale, rc.Width - 200 * scale, 20 * scale), Color(186, 230, 253));
    draw_pill(g, rc.X + rc.Width - 150 * scale, rc.Y + 20 * scale, 130 * scale, 24 * scale, L"ISO 10816-3 • v2", pal::Accent, Color(255, 255, 255), 11.0f * scale);

    // 2x3 grid of sleek info cards
    REAL gap = 12.0f * scale;
    REAL gy = rc.Y + ban_h + gap;
    REAL ch = (rc.Height - ban_h - 3.0f * gap) / 3.0f;
    REAL cw = (rc.Width - gap) * 0.5f;

    auto draw_sec = [&](int col, int row, const wchar_t* badge, const wchar_t* title, const wchar_t* body, const Color& acc, const Color& soft) {
        REAL cx = rc.X + col * (cw + gap);
        REAL cy = gy + row * (ch + gap);
        fill_card(g, cx, cy, cw, ch, 12.0f * scale, true);
        fill_round_rect(g, cx, cy + 12 * scale, 4 * scale, ch - 24 * scale, 2 * scale, acc, nullptr);
        draw_pill(g, cx + 16 * scale, cy + 12 * scale, 74 * scale, 20 * scale, badge, soft, acc, 10.0f * scale);
        draw_text(g, title, fCardT, RectF(cx + 98 * scale, cy + 10 * scale, cw - 114 * scale, 24 * scale), pal::HeaderDark);
        draw_text(g, body, fBody, RectF(cx + 16 * scale, cy + 40 * scale, cw - 30 * scale, ch - 48 * scale), pal::Text, StringAlignmentNear, StringAlignmentNear, true);
    };

    draw_sec(0, 0, L"ШАГ 1", L"Верхнее меню (всё в 1 кнопке)",
             L"• «Вода» — выбор режима: Спокойная вода, Против течения, Лёд.\n"
             L"• «Замеры и экспорт» — 10-сек замер, сохранить на судне или отправить на берег.\n"
             L"• «Датчик» — выбор Д1..Д9 с подсветкой прямо на схеме азипода.\n"
             L"• «Экран» — переключение разрешения как в играх (1280×720 ... Full HD).",
             pal::Accent, pal::AccentSoft);

    draw_sec(1, 0, L"ШАГ 2", L"Вращение азиподов и нагрузка",
             L"• Откройте вкладку «Движители».\n"
             L"• Зажмите левую кнопку мыши на компасе PORT или STBD и крутите на ±180°.\n"
             L"• При повороте сразу меняются нагрузка, температура масла, спектр и графики.\n"
             L"• PORT (левый борт) — красный огонь, STBD (правый) — зелёный.",
             pal::ZoneA, pal::ZoneASoft);

    draw_sec(0, 1, L"ШАГ 3", L"Графики в реальном времени и зум",
             L"• Во вкладке «Графики (Спектры)» данные обновляются автоматически (Live).\n"
             L"• Кнопка «Live: ВКЛ / ПАУЗА» ставит поток на паузу для осмотра.\n"
             L"• Колесо мыши или кнопки «−» / «+» отдаляют и приближают график (0.4x – 25x).\n"
             L"• Зажмите мышь на графике и тяните, чтобы сдвигать область просмотра.",
             pal::HeaderMid, pal::AccentSoft);

    draw_sec(1, 1, L"ШАГ 4", L"Сохранение (открывается в Блокноте)",
             L"• При сохранении на судне создаётся файл .txt (UTF-8) — он сразу открывается\n"
             L"  в обычном Блокноте с читаемым русским текстом.\n"
             L"• Дополнительно пишутся: .csv (Excel), .json и полный архив .svgb.\n"
             L"• В пакете для берега есть shore_report.txt и shore_report.html.",
             pal::ZoneB, pal::ZoneBSoft);

    draw_sec(0, 2, L"НОРМЫ", L"Цветовые зоны ISO 10816-3",
             L"• Зона A (зелёная) — нормальная работа, замечаний нет.\n"
             L"• Зона B (жёлтая) — допустимо, следите за трендом.\n"
             L"• Зона C (оранжевая) — тревога, нужен осмотр и контроль масла (Fe/H2O).\n"
             L"• Зона D (красная) — аварийный уровень вибрации, снизить нагрузку.",
             pal::ZoneC, pal::ZoneCSoft);

    draw_sec(1, 2, L"АНАЛИЗ", L"3 уровня прогнозирования (RUL)",
             L"1) Правила ISO 10816-3 — СКЗ (мм/с), эксцесс и пик-фактор.\n"
             L"2) Спектры БПФ и огибающая Гильберта — 1X, 2X, BFF, BPFO/BPFI.\n"
             L"3) Тренд деградации + маслоанализ (T°C, железо Fe, вода H2O).\n"
             L"Кнопка «Анализ RUL» в шапке выдаёт полную сводку по всем 9 каналам.",
             pal::ZoneD, pal::ZoneDSoft);
}

} // namespace azp_ui