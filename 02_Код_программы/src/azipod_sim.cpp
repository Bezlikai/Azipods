#include "azipod_model.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <iomanip>
#include <numeric>
#include <optional>
#include <random>
#include <sstream>

namespace azp {

// (cleaned)

std::string now_timestamp_human() {
    auto now = std::chrono::system_clock::now();
    std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm_buf{};
#ifdef _WIN32
    localtime_s(&tm_buf, &tt);
#else
    localtime_r(&tt, &tm_buf);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tm_buf, "%Y-%m-%d %H:%M:%S");
    return oss.str();
}

std::string now_timestamp_compact() {
    auto now = std::chrono::system_clock::now();
    std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm_buf{};
#ifdef _WIN32
    localtime_s(&tm_buf, &tt);
#else
    localtime_r(&tt, &tm_buf);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tm_buf, "%Y%m%d_%H%M%S");
    return oss.str();
}

StatTriple compute_stats(const std::vector<double>& vals) {
    StatTriple st;
    if (vals.empty()) return st;
    st.min_val = *std::min_element(vals.begin(), vals.end());
    st.max_val = *std::max_element(vals.begin(), vals.end());
    double sum = std::accumulate(vals.begin(), vals.end(), 0.0);
    st.avg = sum / static_cast<double>(vals.size());
    return st;
}

AppState::AppState() {
    cfg.vessel_mode = svg::VesselMode::AzipodTwin;
    cfg.sample_rate_hz = 2560.0;
    cfg.azipod_stbd_rpm = 190.0;
    cfg.sensor_names = svg::default_sensor_names(svg::VesselMode::AzipodTwin);
    init_paths();
    ensure_dirs();
    load_nb512_index();
    simulate_sea(SeaCondition::CalmWater, false);
    refresh_file_list();
}

#ifdef _WIN32
#include <windows.h>
#endif

void AppState::init_paths() {
    std::filesystem::path probe = std::filesystem::current_path();
#ifdef _WIN32
    wchar_t mod_buf[MAX_PATH]{};
    DWORD n = GetModuleFileNameW(nullptr, mod_buf, MAX_PATH);
    if (n > 0) {
        std::filesystem::path exe_dir = std::filesystem::path(mod_buf).parent_path();
        if (std::filesystem::exists(exe_dir / "01_Данные_судна" / "nb512_procheck.svgb") ||
            std::filesystem::exists(exe_dir / "data" / "nb512_procheck.svgb")) {
            probe = exe_dir;
        } else if (std::filesystem::exists(exe_dir.parent_path() / "01_Данные_судна" / "nb512_procheck.svgb") ||
                   std::filesystem::exists(exe_dir.parent_path() / "data" / "nb512_procheck.svgb")) {
            probe = exe_dir.parent_path();
        } else {
            probe = exe_dir;
        }
    }
#endif
    if (std::filesystem::exists(probe / "01_Данные_судна" / "nb512_procheck.svgb") ||
        std::filesystem::exists(probe / "data" / "nb512_procheck.svgb")) {
        base_dir = probe;
    } else if (std::filesystem::exists(probe.parent_path() / "01_Данные_судна" / "nb512_procheck.svgb") ||
               std::filesystem::exists(probe.parent_path() / "data" / "nb512_procheck.svgb")) {
        base_dir = probe.parent_path();
    } else {
        base_dir = probe;
    }

    if (std::filesystem::exists(base_dir / "01_Данные_судна")) {
        data_dir = base_dir / "01_Данные_судна";
    } else {
        data_dir = base_dir / "data";
    }
    vessel_dir = data_dir / "vessel_archive";
    shore_dir = data_dir / "shore_export";
    config_dir = data_dir / "config";
}

void AppState::ensure_dirs() const {
    std::error_code ec;
    std::filesystem::create_directories(data_dir, ec);
    std::filesystem::create_directories(vessel_dir, ec);
    std::filesystem::create_directories(shore_dir, ec);
    std::filesystem::create_directories(config_dir, ec);
}

bool is_stbd_sensor(const std::string& k) {
    return k == "sensor_5" || k == "sensor_6" || k == "sensor_7" || k == "sensor_8";
}

AuxTelemetry& AppState::aux_for_sensor(const std::string& sensor_key) {
    return is_stbd_sensor(sensor_key) ? stbd_aux : port_aux;
}

const AuxTelemetry& AppState::aux_for_sensor(const std::string& sensor_key) const {
    return is_stbd_sensor(sensor_key) ? stbd_aux : port_aux;
}
namespace {
std::mt19937_64& sim_rng() {
    static std::mt19937_64 rng(static_cast<std::uint64_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count()));
    return rng;
}
double sim_rand(double lo, double hi) {
    std::uniform_real_distribution<double> d(lo, hi);
    return d(sim_rng());
}
std::string sim_zone(double v, const svg::IsoThresholds& th) {
    if (v <= th.a_max) return "A";
    if (v <= th.b_max) return "B";
    if (v <= th.c_max) return "C";
    return "D";
}
} // namespace

void AppState::simulate_sea(SeaCondition cond, bool randomize_seed) {
    sea = cond;
    svg::SimulationSettings sim = svg::SimulationSettings::for_vessel_mode(svg::VesselMode::AzipodTwin);
    sim.duration_sec = 2.0;
    if (cond == SeaCondition::CalmWater) {
        sim.rpm = 185.0; cfg.azipod_stbd_rpm = 186.0;
        sim.power_kw = 14200.0; sim.engine_room_temp = 28.0;
        port_aux = {185.0, 2.0, 48.5, 14.0, 95.0};
        stbd_aux = {186.0, -1.5, 49.0, 15.0, 102.0};
        for (const char* k : svg::kSensorKeys) { sim.fault_modes[k] = "normal"; sim.severities[k] = 0.08; }
    } else if (cond == SeaCondition::AgainstCurrent) {
        sim.rpm = 205.0; cfg.azipod_stbd_rpm = 208.0;
        sim.power_kw = 19800.0; sim.engine_room_temp = 33.5;
        port_aux = {205.0, 12.0, 61.5, 29.0, 210.0};
        stbd_aux = {208.0, 11.5, 63.0, 32.0, 225.0};
        const char* f[9] = {"imbalance","cavitation","misalignment","cavitation","bearing","cavitation","misalignment","cavitation","normal"};
        const double sv[9] = {0.30, 0.38, 0.34, 0.36, 0.32, 0.40, 0.35, 0.39, 0.18};
        for (int i = 0; i < 9; ++i) { sim.fault_modes[svg::kSensorKeys[i]] = f[i]; sim.severities[svg::kSensorKeys[i]] = sv[i]; }
    } else {
        sim.rpm = 160.0; cfg.azipod_stbd_rpm = 158.0;
        sim.power_kw = 23400.0; sim.engine_room_temp = 36.0;
        port_aux = {160.0, 24.0, 72.5, 68.0, 480.0};
        stbd_aux = {158.0, -21.0, 75.0, 82.0, 540.0};
        const char* f[9] = {"bearing","looseness","misalignment","cavitation","bearing","looseness","misalignment","cavitation","electromagnetic_2f"};
        const double sv[9] = {0.58, 0.64, 0.56, 0.68, 0.66, 0.72, 0.62, 0.70, 0.35};
        for (int i = 0; i < 9; ++i) { sim.fault_modes[svg::kSensorKeys[i]] = f[i]; sim.severities[svg::kSensorKeys[i]] = sv[i]; }
    }
    std::optional<std::uint64_t> seed = randomize_seed
        ? std::optional<std::uint64_t>(sim_rng()()) : std::optional<std::uint64_t>(42ULL);
    port_base_temp = port_aux.oil_temp_c;
    stbd_base_temp = stbd_aux.oil_temp_c;
    port_base_iron = port_aux.oil_iron_ppm;
    stbd_base_iron = stbd_aux.oil_iron_ppm;
    active_fault = "normal";
    custom_faults = sim.fault_modes;
    custom_severities = sim.severities;
    current_frame = svg::generate_frame(sim, cfg, now_timestamp_human(), seed);
    base_channels = current_frame.channels;
    rt_history.clear();
    for (const char* ck : svg::kSensorKeys) {
        if (current_frame.channels.count(ck)) rt_history[ck] = current_frame.channels[ck];
    }
    rt_total_sec = static_cast<double>(current_frame.num_samples()) /
                   (current_frame.sample_rate_hz > 1.0 ? current_frame.sample_rate_hz : 2560.0);
    apply_azimuth_load(false, port_aux.azimuth_deg, false);
    apply_azimuth_load(true, stbd_aux.azimuth_deg, false);
    run_diagnostics();
    run_forecast_and_analysis();
    status_line = "Имитация: " + sea_condition_label(cond) +
                  " | ЛБ " + std::to_string(static_cast<int>(port_aux.rpm)) + " об/мин," +
                  " ПрБ " + std::to_string(static_cast<int>(stbd_aux.rpm)) + " об/мин.";
}

void AppState::inject_fault(const std::string& fault_code, bool all_pod) {
    if (diagnostics.count(active_sensor)) {
        prev_freqs = diagnostics[active_sensor].freqs;
        prev_amps_vel = diagnostics[active_sensor].amps_vel;
        prev_sensor = active_sensor;
    }
    active_fault = fault_code;
    double sev = (fault_code == "normal") ? 0.08 : 0.65;
    std::vector<std::string> targets;
    if (all_pod) {
        bool stbd = is_stbd_sensor(active_sensor);
        int start = stbd ? 4 : 0;
        for (int i = start; i < start + 4; ++i) targets.emplace_back(svg::kSensorKeys[i]);
        if (active_sensor == "sensor_9") targets.emplace_back("sensor_9");
    } else {
        targets.push_back(active_sensor);
    }

    double fs = current_frame.sample_rate_hz > 1.0 ? current_frame.sample_rate_hz : 2560.0;
    std::size_t n_samples = current_frame.time_sec.size();
    if (n_samples == 0) n_samples = static_cast<std::size_t>(fs * 2.0);
    std::vector<double> t_vec(n_samples);
    for (std::size_t i = 0; i < n_samples; ++i) t_vec[i] = static_cast<double>(i) / fs;

    for (const auto& k : targets) {
        custom_faults[k] = fault_code;
        custom_severities[k] = sev;
        double rpm = current_frame.channel_rpms.count(k) ? current_frame.channel_rpms[k] : current_frame.rpm;
        base_channels[k] = svg::generate_sensor_signal(t_vec, fs, rpm, fault_code, sev, k, cfg, sim_rng()());
        current_frame.channels[k] = base_channels[k];
        current_frame.channel_modes[k] = fault_code;
    }

    // Also reflect mechanical wear in oil telemetry if bearing/looseness/gear fault injected
    AuxTelemetry& aux = aux_for_sensor(active_sensor);
    double base_fe = is_stbd_sensor(active_sensor) ? stbd_base_iron : port_base_iron;
    double base_t = is_stbd_sensor(active_sensor) ? stbd_base_temp : port_base_temp;
    if (fault_code == "normal") {
        aux.oil_iron_ppm = base_fe;
        aux.oil_temp_c = base_t;
    } else if (fault_code == "bearing" || fault_code == "looseness") {
        aux.oil_iron_ppm = std::max(base_fe, 74.0);
        aux.oil_temp_c = std::max(base_t, 73.0);
    } else {
        aux.oil_iron_ppm = std::max(base_fe, 38.0);
        aux.oil_temp_c = std::max(base_t, 62.0);
    }

    apply_azimuth_load(is_stbd_sensor(active_sensor), aux.azimuth_deg, false);
    run_diagnostics();
    run_forecast_and_analysis();
    status_line = "Внесена неисправность [" + svg::fault_mode_display_name(fault_code) + "] на " + active_sensor;
}

void AppState::run_diagnostics_for(const std::string& key) {
    auto it = current_frame.channels.find(key);
    if (it == current_frame.channels.end() || it->second.empty()) return;
    double rpm = current_frame.rpm;
    auto rit = current_frame.channel_rpms.find(key);
    if (rit != current_frame.channel_rpms.end() && rit->second > 1.0) rpm = rit->second;
    diagnostics[key] = svg::analyze_signal(it->second, key, rpm, current_frame.sample_rate_hz, cfg);
}

void AppState::run_diagnostics() {
    diagnostics.clear();
    for (const char* ck : svg::kSensorKeys) {
        run_diagnostics_for(std::string(ck));
    }
}

void AppState::apply_azimuth_load(bool is_stbd, double azimuth_deg, bool fast_preview) {
    double rad = azimuth_deg * 3.14159265358979323846 / 180.0;
    double s = std::fabs(std::sin(rad));
    double c = (1.0 - std::cos(rad)) * 0.5;
    double load_mult = 1.0 + 0.85 * s + 0.45 * c;
    if (is_stbd) {
        stbd_aux.azimuth_deg = azimuth_deg;
        stbd_aux.oil_temp_c = stbd_base_temp + 8.5 * s + 4.0 * c;
    } else {
        port_aux.azimuth_deg = azimuth_deg;
        port_aux.oil_temp_c = port_base_temp + 8.5 * s + 4.0 * c;
    }
    if (fast_preview) {
        // Ultra-fast O(1) preview during mouse drag — zero lag!
        int start_i = is_stbd ? 4 : 0;
        for (int i = start_i; i < start_i + 4; ++i) {
            std::string key = svg::kSensorKeys[i];
            if (diagnostics.count(key)) {
                auto& d = diagnostics[key];
                double base_rms = 0.65 + (sea == SeaCondition::Ice ? 4.2 : sea == SeaCondition::AgainstCurrent ? 1.8 : 0.0);
                if (custom_faults.count(key) && custom_faults[key] != "normal") base_rms += 3.5;
                d.rms_vel_mms = base_rms * load_mult;
                d.iso_zone = sim_zone(d.rms_vel_mms, d.iso_zone_thresholds);
            }
        }
        return;
    }

    if (diagnostics.count(active_sensor)) {
        prev_freqs = diagnostics[active_sensor].freqs;
        prev_amps_vel = diagnostics[active_sensor].amps_vel;
        prev_sensor = active_sensor;
    }
    int start_i = is_stbd ? 4 : 0;
    for (int i = start_i; i < start_i + 4; ++i) {
        std::string key = svg::kSensorKeys[i];
        auto bit = base_channels.find(key);
        if (bit == base_channels.end() || bit->second.empty()) continue;
        auto& dst = current_frame.channels[key];
        const auto& src = bit->second;
        dst.resize(src.size());
        double fs = current_frame.sample_rate_hz > 1.0 ? current_frame.sample_rate_hz : 2560.0;
        double cross_freq = 12.0 + 28.0 * s + 10.0 * c;
        double cross_amp = (0.35 + 1.45 * s + 0.55 * c) * ((sea == SeaCondition::Ice) ? 1.8 : 1.0);
        for (std::size_t n = 0; n < src.size(); ++n) {
            double t = static_cast<double>(n) / fs;
            double wobble = cross_amp * std::sin(6.283185307179586 * cross_freq * t + rt_phase);
            dst[n] = src[n] * load_mult + wobble;
        }
        run_diagnostics_for(key);
    }
    run_forecast_and_analysis();
}

void AppState::step_realtime(double phase_sec, bool only_active) {
    rt_phase = phase_sec;
    double fs = current_frame.sample_rate_hz > 1.0 ? current_frame.sample_rate_hz : 2560.0;
    double noise_amp = (sea == SeaCondition::Ice) ? 0.55 : (sea == SeaCondition::AgainstCurrent) ? 0.25 : 0.08;
    const std::size_t chunk_len = 256; // 0.1s per tick appended to rolling history
    const std::size_t max_hist = static_cast<std::size_t>(fs * 14.0); // keep 14s rolling history

    auto update_one = [&](const std::string& key) {
        auto bit = base_channels.find(key);
        if (bit == base_channels.end() || bit->second.empty()) return;
        bool is_stbd = is_stbd_sensor(key);
        double az = is_stbd ? stbd_aux.azimuth_deg : port_aux.azimuth_deg;
        double rad = az * 3.14159265358979323846 / 180.0;
        double s = std::fabs(std::sin(rad));
        double c = (1.0 - std::cos(rad)) * 0.5;
        double load_mult = (is_stbd || key == "sensor_1" || key == "sensor_2" || key == "sensor_3" || key == "sensor_4")
            ? (1.0 + 0.85 * s + 0.45 * c) : 1.0;
        const auto& src = bit->second;
        auto& dst = current_frame.channels[key];
        std::size_t N = src.size();
        dst.resize(N);
        std::size_t shift = static_cast<std::size_t>(std::fmod(phase_sec * 180.0, static_cast<double>(N)));
        double cross_freq = 12.0 + 28.0 * s + 10.0 * c;
        double cross_amp = (0.35 + 1.45 * s + 0.55 * c) * ((sea == SeaCondition::Ice) ? 1.8 : 1.0);
        for (std::size_t n = 0; n < N; ++n) {
            double t = static_cast<double>(n) / fs;
            double base_v = src[(n + shift) % N];
            double wobble = cross_amp * std::sin(6.283185307179586 * cross_freq * t + phase_sec * 3.1);
            double jitter = sim_rand(-noise_amp, noise_amp);
            dst[n] = base_v * load_mult + wobble + jitter;
        }
        auto& hist = rt_history[key];
        hist.insert(hist.end(), dst.end() - std::min(chunk_len, dst.size()), dst.end());
        if (hist.size() > max_hist) {
            hist.erase(hist.begin(), hist.begin() + static_cast<std::ptrdiff_t>(hist.size() - max_hist));
        }
        run_diagnostics_for(key);
    };
    rt_total_sec += static_cast<double>(chunk_len) / fs;
    if (only_active) {
        update_one(active_sensor);
    } else {
        for (const char* ck : svg::kSensorKeys) update_one(std::string(ck));
    }
}

void AppState::run_forecast_and_analysis() {
    predictions.clear();
    history.clear();
    for (const char* ck : svg::kSensorKeys) {
        std::string key(ck);
        auto dit = diagnostics.find(key);
        if (dit == diagnostics.end()) continue;
        const auto& diag = dit->second;
        auto ha = svg::compute_health_and_anomaly(diag, cfg);
        std::vector<svg::HistoryPoint> pts;
        const int steps = 12;
        double tf = (sea == SeaCondition::Ice) ? 0.55 : (sea == SeaCondition::AgainstCurrent) ? 0.28 : 0.06;
        double base_vel = std::max(0.25, diag.rms_vel_mms / (1.0 + tf));
        for (int i = 0; i < steps; ++i) {
            double frac = static_cast<double>(i) / static_cast<double>(steps - 1);
            svg::HistoryPoint hp;
            hp.step_idx = i;
            hp.running_hours = current_frame.running_hours - static_cast<double>(steps - 1 - i) * 12.0;
            hp.rms_vel_mms = (i == steps - 1) ? diag.rms_vel_mms : base_vel * (1.0 + tf * frac * frac);
            hp.kurtosis_val = 2.9 + (diag.kurtosis_val - 2.9) * frac;
            hp.crest_factor = 1.6 + (diag.crest_factor - 1.6) * frac;
            hp.health_index = std::min(100.0, ha.health_index + (1.0 - frac) * (tf * 38.0));
            hp.anomaly_score = std::max(0.0, ha.anomaly_score * (0.35 + 0.65 * frac));
            pts.push_back(hp);
        }
        history[key] = pts;
        predictions[key] = svg::predict_sensor_failure(key, diag, pts, cfg);
    }
    status_line = "Анализ и прогноз RUL обновлены для всех активных каналов.";
}

BurstSample AppState::take_single_burst_sample(int idx_1based, const std::string& sensor_key) {
    BurstSample bs;
    bs.index = idx_1based;
    bs.elapsed_sec = static_cast<double>(idx_1based);
    const AuxTelemetry& base_aux = aux_for_sensor(sensor_key);
    double j = (sea == SeaCondition::Ice) ? 0.14 : (sea == SeaCondition::AgainstCurrent) ? 0.06 : 0.02;
    bs.aux.rpm = std::max(0.0, base_aux.rpm + sim_rand(-3.5, 3.5) * (1.0 + j * 8.0));
    bs.aux.azimuth_deg = base_aux.azimuth_deg + sim_rand(-0.6, 0.6) * (1.0 + j * 6.0);
    bs.aux.oil_temp_c = base_aux.oil_temp_c + sim_rand(-0.8, 0.8) * (1.0 + j * 5.0);
    bs.aux.oil_iron_ppm = std::max(0.0, base_aux.oil_iron_ppm + sim_rand(-1.5, 1.8) * (1.0 + j * 8.0));
    bs.aux.oil_water_ppm = std::max(0.0, base_aux.oil_water_ppm + sim_rand(-8.0, 9.0) * (1.0 + j * 6.0));
    auto dit = diagnostics.find(sensor_key);
    double bv = (dit != diagnostics.end()) ? dit->second.rms_vel_mms : 1.2;
    double ba = (dit != diagnostics.end()) ? dit->second.rms_acc_ms2 : 0.8;
    double bk = (dit != diagnostics.end()) ? dit->second.kurtosis_val : 3.0;
    double bc = (dit != diagnostics.end()) ? dit->second.crest_factor : 1.8;
    double wave = 1.0 + sim_rand(-j, j);
    if (sea == SeaCondition::Ice && (idx_1based == 4 || idx_1based == 8)) wave *= 1.28;
    bs.rms_vel_mms = std::max(0.05, bv * wave);
    bs.rms_acc_ms2 = std::max(0.02, ba * wave);
    bs.kurtosis = std::max(1.5, bk + sim_rand(-0.18, 0.25) * (sea == SeaCondition::Ice ? 2.5 : 1.0));
    bs.crest_factor = std::max(1.0, bc + sim_rand(-0.12, 0.18) * (sea == SeaCondition::Ice ? 2.5 : 1.0));
    return bs;
}

void AppState::finalize_burst(const std::string& sensor_key, const std::vector<BurstSample>& samples) {
    last_burst = BurstSummary{};
    last_burst.valid = !samples.empty();
    last_burst.sensor_key = sensor_key;
    last_burst.sensor_name = cfg.get_sensor_name(sensor_key);
    last_burst.timestamp = now_timestamp_human();
    last_burst.sea = sea;
    last_burst.samples = samples;
    std::vector<double> vv, va, vk, vc, vr, vang, vt, vfe, vh2o;
    for (const auto& s : samples) {
        vv.push_back(s.rms_vel_mms); va.push_back(s.rms_acc_ms2);
        vk.push_back(s.kurtosis); vc.push_back(s.crest_factor);
        vr.push_back(s.aux.rpm); vang.push_back(s.aux.azimuth_deg);
        vt.push_back(s.aux.oil_temp_c); vfe.push_back(s.aux.oil_iron_ppm);
        vh2o.push_back(s.aux.oil_water_ppm);
    }
    last_burst.vel_mms = compute_stats(vv);
    last_burst.acc_ms2 = compute_stats(va);
    last_burst.kurtosis = compute_stats(vk);
    last_burst.crest = compute_stats(vc);
    last_burst.rpm = compute_stats(vr);
    last_burst.azimuth_deg = compute_stats(vang);
    last_burst.oil_temp_c = compute_stats(vt);
    last_burst.oil_iron_ppm = compute_stats(vfe);
    last_burst.oil_water_ppm = compute_stats(vh2o);
    last_burst.iso_zone = sim_zone(last_burst.vel_mms.avg, cfg.get_iso_thresholds(sensor_key));
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2)
        << "10-сек замер (10 отсчётов): СКЗ ср=" << last_burst.vel_mms.avg
        << " (мин=" << last_burst.vel_mms.min_val << ", макс=" << last_burst.vel_mms.max_val << ") мм/с, "
        << "Зона " << last_burst.iso_zone << ", T=" << last_burst.oil_temp_c.avg
        << " °C, Fe=" << last_burst.oil_iron_ppm.avg << " ppm, H2O=" << last_burst.oil_water_ppm.avg << " ppm.";
    last_burst.summary_note = oss.str();
    status_line = last_burst.summary_note;
}

bool AppState::load_nb512_index() {
    nb512_entries.clear();
    auto p = data_dir / "nb512_procheck.svgb";
    if (!std::filesystem::exists(p)) return false;
    try { nb512_entries = svg::list_svgb_entries(p); return !nb512_entries.empty(); } catch (...) { return false; }
}

bool AppState::load_nb512_entry(std::size_t index) {
    if (index >= nb512_entries.size()) return false;
    auto p = data_dir / "nb512_procheck.svgb";
    try {
        current_frame = svg::load_svgb_measurement(p, index);
        port_aux.rpm = current_frame.rpm;
        stbd_aux.rpm = current_frame.channel_rpms.count("sensor_5") ? current_frame.channel_rpms["sensor_5"] : current_frame.rpm;
        base_channels = current_frame.channels;
        rt_history.clear();
        for (const char* ck : svg::kSensorKeys) {
            if (current_frame.channels.count(ck)) rt_history[ck] = current_frame.channels[ck];
        }
        rt_total_sec = static_cast<double>(current_frame.num_samples()) /
                       (current_frame.sample_rate_hz > 1.0 ? current_frame.sample_rate_hz : 2560.0);
        run_diagnostics();
        run_forecast_and_analysis();
        status_line = "Загружен реальный архив NB 512: " + nb512_entries[index].label;
        return true;
    } catch (...) { status_line = "Ошибка загрузки записи NB 512."; return false; }
}

} // namespace azp
