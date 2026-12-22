#pragma once

#include "svg_config.hpp"
#include "svg_dsp.hpp"
#include "svg_loaders.hpp"
#include "svg_predictor.hpp"
#include "svg_simulator.hpp"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace azp {

enum class SeaCondition {
    CalmWater,
    AgainstCurrent,
    Ice
};

inline std::string sea_condition_key(SeaCondition c) {
    switch (c) {
        case SeaCondition::CalmWater: return "calm_water";
        case SeaCondition::AgainstCurrent: return "against_current";
        case SeaCondition::Ice: return "ice";
    }
    return "calm_water";
}

inline std::string sea_condition_label(SeaCondition c) {
    switch (c) {
        case SeaCondition::CalmWater: return "Спокойная вода";
        case SeaCondition::AgainstCurrent: return "Против течения";
        case SeaCondition::Ice: return "Лёд";
    }
    return "Спокойная вода";
}

struct AuxTelemetry {
    double rpm = 190.0;            // Датчик оборотов, об/мин
    double azimuth_deg = 0.0;      // Датчик угла поворота ВРК, град
    double oil_temp_c = 52.0;      // Температура масла, °C
    double oil_iron_ppm = 18.0;    // Содержание железа в масле, ppm
    double oil_water_ppm = 120.0;  // Содержание воды в масле, ppm
};

struct StatTriple {
    double avg = 0.0;
    double min_val = 0.0;
    double max_val = 0.0;
};

struct BurstSample {
    int index = 0;                 // 1..10
    double elapsed_sec = 0.0;      // 1..10 с
    double rms_vel_mms = 0.0;
    double rms_acc_ms2 = 0.0;
    double kurtosis = 3.0;
    double crest_factor = 1.0;
    AuxTelemetry aux;
};

struct BurstSummary {
    bool valid = false;
    std::string sensor_key;
    std::string sensor_name;
    std::string timestamp;
    SeaCondition sea = SeaCondition::CalmWater;
    std::vector<BurstSample> samples;
    StatTriple vel_mms;
    StatTriple acc_ms2;
    StatTriple kurtosis;
    StatTriple crest;
    StatTriple rpm;
    StatTriple azimuth_deg;
    StatTriple oil_temp_c;
    StatTriple oil_iron_ppm;
    StatTriple oil_water_ppm;
    std::string iso_zone = "A";
    std::string summary_note;
};

struct ArchiveRecordInfo {
    std::string filename;
    std::filesystem::path full_path;
    std::string timestamp;
    std::string category;   // "vessel_archive", "shore_export", "nb512", "config"
    std::string status;     // "На судне", "Отправлено на берег", "Эталон NB512", "Конфиг"
    std::uintmax_t size_bytes = 0;
};

struct AppState {
    svg::HardwareConfig cfg;
    svg::MeasurementFrame current_frame;
    std::map<std::string, svg::DiagnosticResult> diagnostics;
    std::map<std::string, svg::PredictionResult> predictions;
    std::map<std::string, std::vector<svg::HistoryPoint>> history;
    AuxTelemetry port_aux;
    AuxTelemetry stbd_aux;
    SeaCondition sea = SeaCondition::CalmWater;
    std::string active_sensor = "sensor_1";
    std::string active_fault = "normal";
    BurstSummary last_burst;
    std::vector<ArchiveRecordInfo> archive_files;
    std::vector<svg::SvgbEntryInfo> nb512_entries;
    std::filesystem::path base_dir;
    std::filesystem::path vessel_dir;
    std::filesystem::path shore_dir;
    std::filesystem::path config_dir;
    std::filesystem::path data_dir;
    int total_saved_on_vessel = 0;
    int total_sent_to_shore = 0;
    std::string status_line;

    AppState();
    void init_paths();
    void ensure_dirs() const;
    void refresh_file_list();
    void simulate_sea(SeaCondition cond, bool randomize_seed = true);
    void inject_fault(const std::string& fault_code, bool all_pod = false);
    void run_diagnostics();
    void run_diagnostics_for(const std::string& key);
    void run_forecast_and_analysis();
    void step_realtime(double phase_sec, bool only_active = true);
    void apply_azimuth_load(bool is_stbd, double azimuth_deg, bool fast_preview = false);
    double port_base_temp = 48.5;
    double stbd_base_temp = 49.0;
    double port_base_iron = 14.0;
    double stbd_base_iron = 15.0;
    double rt_phase = 0.0;
    std::map<std::string, std::string> custom_faults;
    std::map<std::string, double> custom_severities;
    std::map<std::string, std::vector<double>> base_channels;
    // Rolling continuous history for real-time time-signal zooming
    std::map<std::string, std::vector<double>> rt_history;
    double rt_total_sec = 0.0;
    // Previous spectrum snapshot for comparison
    std::vector<double> prev_freqs;
    std::vector<double> prev_amps_vel;
    std::string prev_sensor;
    BurstSample take_single_burst_sample(int idx_1based, const std::string& sensor_key);
    void finalize_burst(const std::string& sensor_key, const std::vector<BurstSample>& samples);
    bool load_nb512_index();
    bool load_nb512_entry(std::size_t index);
    std::filesystem::path save_current_to_vessel(std::string* out_err = nullptr);
    std::filesystem::path export_vessel_to_shore(std::string* out_err = nullptr);
    AuxTelemetry& aux_for_sensor(const std::string& sensor_key);
    const AuxTelemetry& aux_for_sensor(const std::string& sensor_key) const;
    std::string build_analysis_report_text() const;
};

std::string now_timestamp_human();
std::string now_timestamp_compact();
StatTriple compute_stats(const std::vector<double>& vals);

} // namespace azp
