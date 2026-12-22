#include "svg_predictor.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace svg {

HealthAnomaly compute_health_and_anomaly(const DiagnosticResult& diag, const HardwareConfig& cfg) {
    const auto thresholds = cfg.get_iso_thresholds(diag.sensor_key);
    const double vel_ratio = diag.rms_vel_mms / std::max(thresholds.c_max, 1.0);
    const double kurt_excess = std::max(diag.kurtosis_val - 3.0, 0.0) / 5.0;
    const double env_max = std::max({diag.env_bpfo, diag.env_bpfi, diag.env_1x});
    const double env_score = std::min(env_max / 1.5, 1.2);
    const double crest_excess = std::max(diag.crest_factor - 3.2, 0.0) / 4.5;

    const double raw_risk = 0.55 * vel_ratio + 0.22 * kurt_excess + 0.15 * env_score + 0.08 * crest_excess;
    const double anomaly_score = std::clamp(raw_risk * 85.0, 0.0, 100.0);
    const double health_index = std::clamp(100.0 - anomaly_score, 0.0, 100.0);
    return {health_index, anomaly_score};
}

PredictionResult predict_sensor_failure(const std::string& sensor_key,
                                        const DiagnosticResult& latest_diag,
                                        const std::vector<HistoryPoint>& history,
                                        const HardwareConfig& cfg) {
    const auto ha = compute_health_and_anomaly(latest_diag, cfg);
    const double health = ha.health_index;
    const double anomaly = ha.anomaly_score;
    const auto thresholds = cfg.get_iso_thresholds(sensor_key);
    const double zone_b_max = thresholds.b_max;
    const double zone_c_max = thresholds.c_max;

    std::string stage;
    const bool zone_ab = (latest_diag.iso_zone == "A" || latest_diag.iso_zone == "B");
    if (health >= 82.0 && zone_ab) {
        stage = "Штатно";
    } else if (health >= 60.0 && zone_ab) {
        stage = "Ранняя стадия (зарождение дефекта)";
    } else if (latest_diag.iso_zone == "C" || health >= 30.0) {
        stage = "Прогрессирует (планировать ТО)";
    } else {
        stage = "Критическая стадия (высокий риск отказа)";
    }

    PredictionResult res;
    res.sensor_key = sensor_key;
    res.health_index = health;
    res.anomaly_score = anomaly;
    res.degradation_stage = stage;

    if (history.size() < 3) {
        const double cur_h = history.empty() ? 0.0 : history.back().running_hours;
        res.rul_hours = std::nullopt;
        res.rul_warning_hours = std::nullopt;
        res.trend_slope_mms_per_100h = 0.0;
        res.forecast_hours = {cur_h};
        res.forecast_vel_mms = {latest_diag.rms_vel_mms};
        res.summary_text = "Недостаточно точек истории (<3) для расчёта тренда RUL. Накопите замеры или запустите симуляцию рейса.";
        return res;
    }

    const std::size_t n = history.size();
    std::vector<double> hours(n);
    std::vector<double> vels(n);
    std::vector<double> kurts(n);
    for (std::size_t i = 0; i < n; ++i) {
        hours[i] = history[i].running_hours;
        vels[i] = history[i].rms_vel_mms;
        kurts[i] = history[i].kurtosis_val;
    }

    auto [min_h_it, max_h_it] = std::minmax_element(hours.begin(), hours.end());
    if ((*max_h_it - *min_h_it) < 1e-6) {
        for (std::size_t i = 0; i < n; ++i) {
            hours[i] = static_cast<double>(i);
        }
    }

    std::vector<double> h_rel(n);
    for (std::size_t i = 0; i < n; ++i) {
        h_rel[i] = hours[i] - hours[0];
    }

    // weights = np.linspace(0.4, 1.5, n)
    std::vector<double> weights(n);
    double w_sum = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        weights[i] = 0.4 + (1.5 - 0.4) * (static_cast<double>(i) / static_cast<double>(n - 1));
        w_sum += weights[i];
    }

    double h_mean = 0.0;
    double v_mean = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        h_mean += weights[i] * h_rel[i];
        v_mean += weights[i] * vels[i];
    }
    h_mean /= w_sum;
    v_mean /= w_sum;

    double denom = 0.0;
    double numer = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double dh = h_rel[i] - h_mean;
        denom += weights[i] * dh * dh;
        numer += weights[i] * dh * (vels[i] - v_mean);
    }
    const double slope = (denom > 1e-9) ? (numer / denom) : 0.0;
    const double intercept = v_mean - slope * h_mean;

    const double cur_h = hours.back();
    const double cur_v = vels.back();
    const double slope_per_100h = slope * 100.0;

    const double span = std::max(hours.back() - hours.front(), 24.0);
    const double horizon = std::max(span * 0.65, 120.0);

    constexpr std::size_t kForecastPts = 30;
    std::vector<double> f_hours_rel(kForecastPts);
    std::vector<double> f_hours(kForecastPts);
    for (std::size_t i = 0; i < kForecastPts; ++i) {
        const double frac = static_cast<double>(i) / static_cast<double>(kForecastPts - 1);
        f_hours_rel[i] = h_rel.back() + horizon * frac;
        f_hours[i] = hours[0] + f_hours_rel[i];
    }

    double accel = 0.0;
    if (n >= 6 && slope > 0.0) {
        const double recent_slope = (vels[n - 1] - vels[n - 4]) / std::max(hours[n - 1] - hours[n - 4], 1e-6);
        if (recent_slope > slope * 1.15) {
            accel = 0.35 * (recent_slope - slope) / std::max(horizon, 1.0);
        }
    }

    const double base_start = std::max(cur_v, intercept + slope * h_rel.back());
    std::vector<double> f_vels(kForecastPts);
    for (std::size_t i = 0; i < kForecastPts; ++i) {
        const double dt_f = f_hours_rel[i] - h_rel.back();
        f_vels[i] = std::max(0.0, base_start + std::max(slope, 0.0) * dt_f + accel * (dt_f * dt_f));
    }

    auto time_to_threshold = [&](double threshold) -> std::optional<double> {
        if (cur_v >= threshold) return 0.0;
        if (slope <= 1e-5) return std::nullopt;
        for (std::size_t i = 0; i < kForecastPts; ++i) {
            if (f_vels[i] >= threshold) {
                return std::max(f_hours[i] - cur_h, 0.0);
            }
        }
        const double est = (threshold - cur_v) / slope;
        return std::min(est, 5000.0);
    };

    const auto rul_warn = time_to_threshold(zone_b_max);
    const auto rul_crit = time_to_threshold(zone_c_max);

    const bool kurt_rising = (n >= 4) && (kurts.back() > 4.2) &&
                             (kurts.back() > ((kurts[0] + kurts[1] + kurts[2]) / 3.0) + 0.8);

    char buf[512];
    if (rul_crit.has_value() && *rul_crit == 0.0) {
        res.summary_text = "КРИТИЧНО: порог Зоны D уже превышен! Требуется немедленное снижение нагрузки / останов и ревизия.";
    } else if (rul_crit.has_value() && *rul_crit <= 48.0) {
        std::snprintf(buf, sizeof(buf),
                      "ОПАСНО: прогнозируемое достижение аварийного порога через ~%.1f ч. Планируйте ТО в ближайшем порту.",
                      *rul_crit);
        res.summary_text = buf;
    } else if (rul_crit.has_value() && *rul_crit <= 200.0) {
        std::snprintf(buf, sizeof(buf),
                      "ВНИМАНИЕ: устойчивый рост вибрации (+%.2f мм/с за 100 ч). Ресурс до Зоны D ~%.0f ч.",
                      slope_per_100h, *rul_crit);
        res.summary_text = buf;
    } else if (kurt_rising) {
        res.summary_text = "РАННИЙ ПРОГНОЗ: общий СКЗ ещё в норме, но зафиксирован рост ударного эксцесса (зарождение дефекта).";
    } else if (slope > 1e-4) {
        if (rul_crit.has_value()) {
            std::snprintf(buf, sizeof(buf),
                          "Лёгкий дрейф тренда (+%.2f мм/с за 100 ч). Прогноз ресурса > %.0f ч.",
                          slope_per_100h, *rul_crit);
            res.summary_text = buf;
        } else {
            res.summary_text = "Состояние стабильное, тренд роста минимальный.";
        }
    } else {
        res.summary_text = "Деградация не выявлена. Параметры стабильны.";
    }

    res.rul_hours = rul_crit;
    res.rul_warning_hours = rul_warn;
    res.trend_slope_mms_per_100h = slope_per_100h;
    res.forecast_hours = std::move(f_hours);
    res.forecast_vel_mms = std::move(f_vels);
    return res;
}

} // namespace svg
