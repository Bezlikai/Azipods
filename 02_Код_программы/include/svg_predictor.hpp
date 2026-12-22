#pragma once

#include "svg_config.hpp"
#include "svg_dsp.hpp"

#include <optional>
#include <string>
#include <vector>

namespace svg {

struct HistoryPoint {
    int step_idx = 0;
    double running_hours = 0.0;
    std::string timestamp;
    double rms_vel_mms = 0.0;
    double kurtosis_val = 3.0;
    double env_peak = 0.0;
    double crest_factor = 1.0;
    double health_index = 100.0;
    double anomaly_score = 0.0;
};

struct PredictionResult {
    std::string sensor_key;
    double health_index = 100.0;
    double anomaly_score = 0.0;
    std::string degradation_stage;
    std::optional<double> rul_hours;
    std::optional<double> rul_warning_hours;
    double trend_slope_mms_per_100h = 0.0;
    std::vector<double> forecast_hours;
    std::vector<double> forecast_vel_mms;
    std::string summary_text;
};

struct HealthAnomaly {
    double health_index = 100.0;
    double anomaly_score = 0.0;
};

HealthAnomaly compute_health_and_anomaly(const DiagnosticResult& diag, const HardwareConfig& cfg);

PredictionResult predict_sensor_failure(const std::string& sensor_key,
                                        const DiagnosticResult& latest_diag,
                                        const std::vector<HistoryPoint>& history,
                                        const HardwareConfig& cfg);

} // namespace svg
