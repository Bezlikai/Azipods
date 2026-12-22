#include "svg_simulator.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <utility>

namespace svg {

namespace {

constexpr double kPi = 3.1415926535897932384626433832795;

std::string format_local_time(std::time_t tt) {
    std::tm tm_buf{};
#ifdef _WIN32
    localtime_s(&tm_buf, &tt);
#else
    localtime_r(&tt, &tm_buf);
#endif
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
                  tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
                  tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec);
    return std::string(buf);
}

std::vector<double> convolve_same(const std::vector<double>& a, const std::vector<double>& v) {
    const std::size_t n = a.size();
    const std::size_t m = v.size();
    std::vector<double> out(n, 0.0);
    if (n == 0 || m == 0) return out;
    const std::size_t offset = (m - 1) / 2;
    for (std::size_t i = 0; i < n; ++i) {
        double acc = 0.0;
        const std::size_t k = i + offset;
        const std::size_t j_min = (k >= n) ? (k - n + 1) : 0;
        const std::size_t j_max = std::min(m - 1, k);
        for (std::size_t j = j_min; j <= j_max; ++j) {
            acc += a[k - j] * v[j];
        }
        out[i] = acc;
    }
    return out;
}

} // namespace

SimulationSettings::SimulationSettings() {
    fault_modes = {
        {"sensor_1", "normal"},
        {"sensor_2", "misalignment"},
        {"sensor_3", "bearing"},
        {"sensor_4", "cavitation"},
        {"sensor_5", "normal"},
        {"sensor_6", "gear_wear"},
        {"sensor_7", "normal"},
        {"sensor_8", "hydraulic_pulsation"},
        {"sensor_9", "normal"},
    };
    severities = {
        {"sensor_1", 0.10},
        {"sensor_2", 0.45},
        {"sensor_3", 0.55},
        {"sensor_4", 0.40},
        {"sensor_5", 0.12},
        {"sensor_6", 0.32},
        {"sensor_7", 0.14},
        {"sensor_8", 0.28},
        {"sensor_9", 0.12},
    };
}

SimulationSettings SimulationSettings::for_vessel_mode(VesselMode mode) {
    SimulationSettings s;
    if (mode == VesselMode::AzipodTwin) {
        s.rpm = 190.0;
        s.power_kw = 18000.0;
        s.running_hours = 18420.0;
        s.engine_room_temp = 29.5;
        s.duration_sec = 3.2;
        s.fault_modes = {
            {"sensor_1", "normal"},
            {"sensor_2", "bearing"},
            {"sensor_3", "misalignment"},
            {"sensor_4", "normal"},
            {"sensor_5", "normal"},
            {"sensor_6", "cavitation"},
            {"sensor_7", "normal"},
            {"sensor_8", "normal"},
            {"sensor_9", "normal"},
        };
        s.severities = {
            {"sensor_1", 0.12},
            {"sensor_2", 0.56},
            {"sensor_3", 0.44},
            {"sensor_4", 0.14},
            {"sensor_5", 0.11},
            {"sensor_6", 0.42},
            {"sensor_7", 0.12},
            {"sensor_8", 0.10},
            {"sensor_9", 0.12},
        };
    }
    return s;
}

void MeasurementFrame::ensure_all_channels(const HardwareConfig* cfg) {
    const std::size_t n = time_sec.size();
    for (const char* k : kSensorKeys) {
        const std::string key(k);
        const bool had_ch = channels.find(key) != channels.end();
        if (!had_ch) {
            channels[key] = std::vector<double>(n, 0.0);
        } else if (channels[key].size() < n) {
            channels[key].resize(n, 0.0);
        }
        if (channel_modes.find(key) == channel_modes.end()) {
            channel_modes[key] = had_ch ? "normal" : "empty";
        }
        if (channel_rpms.find(key) == channel_rpms.end()) {
            if (cfg != nullptr) {
                channel_rpms[key] = cfg->get_channel_rpm(key, rpm);
            } else {
                const auto& profiles = (vessel_mode == "azipod_twin")
                    ? azipod_system_profiles()
                    : classic_system_profiles();
                auto it = profiles.find(key);
                if (it != profiles.end()) {
                    channel_rpms[key] = it->second.uses_main_rpm ? rpm : it->second.nominal_rpm;
                } else {
                    channel_rpms[key] = rpm;
                }
            }
        }
    }
}

std::vector<double> generate_sensor_signal(const std::vector<double>& t,
                                           double fs,
                                           double rpm,
                                           const std::string& mode,
                                           double severity,
                                           const std::string& sensor_key,
                                           const HardwareConfig& cfg,
                                           std::mt19937_64& rng) {
    const std::size_t n = t.size();
    std::vector<double> sig(n, 0.0);
    if (n == 0) return sig;

    const double sev = std::clamp(severity, 0.0, 1.0);
    const double rot_hz = std::max(rpm / 60.0, 0.5);
    const auto& profile = cfg.get_profile(sensor_key);
    const std::string& sys_type = profile.system_type;

    const int blades = std::max(sys_type == "thruster" ? cfg.thruster_blades : cfg.propeller_blades, 1);
    const double bff_hz = rot_hz * static_cast<double>(blades);
    const int teeth = std::max(sys_type == "thruster" ? cfg.thruster_bevel_teeth : cfg.gearbox_pinion_teeth, 1);
    const double gmf_hz = rot_hz * static_cast<double>(teeth);
    double firing_hz = 0.0;
    if (sys_type == "diesel_gen") {
        firing_hz = rot_hz * (static_cast<double>(std::max(cfg.dg_cylinders, 1)) / (cfg.dg_strokes == 4 ? 2.0 : 1.0));
    } else {
        firing_hz = rot_hz * (static_cast<double>(std::max(cfg.engine_cylinders, 1)) / (cfg.engine_strokes == 4 ? 2.0 : 1.0));
    }
    const double vp_hz = rot_hz * static_cast<double>(std::max(
        sys_type == "pumps_compressors" ? cfg.pump_vanes : cfg.steering_pistons, 1));

    std::normal_distribution<double> norm_base(0.0, 0.05 + 0.03 * sev);
    std::uniform_real_distribution<double> uni_phase(0.0, 2.0 * kPi);
    const double phase_1x = uni_phase(rng);
    const double v_to_a = 2.0 * kPi * rot_hz / 1000.0;

    for (std::size_t i = 0; i < n; ++i) {
        sig[i] = norm_base(rng) + (0.55 * v_to_a) * std::sin(2.0 * kPi * rot_hz * t[i] + phase_1x);
    }

    const bool is_azipod = (sys_type.rfind("azipod_", 0) == 0);
    if ((sys_type == "main_engine" || sys_type == "diesel_gen") && firing_hz < 0.45 * fs) {
        for (std::size_t i = 0; i < n; ++i) sig[i] += 0.12 * std::sin(2.0 * kPi * firing_hz * t[i]);
    } else if ((sys_type == "shaft_line" || sys_type == "propeller" || is_azipod) && bff_hz < 0.45 * fs) {
        const double amp = is_azipod ? (0.40 * (2.0 * kPi * bff_hz / 1000.0)) : 0.10;
        for (std::size_t i = 0; i < n; ++i) sig[i] += amp * std::sin(2.0 * kPi * bff_hz * t[i]);
    } else if (sys_type == "gearbox" && gmf_hz < 0.45 * fs) {
        for (std::size_t i = 0; i < n; ++i) sig[i] += 0.18 * std::sin(2.0 * kPi * gmf_hz * t[i]);
    } else if (sys_type == "thruster") {
        if (bff_hz < 0.45 * fs) {
            for (std::size_t i = 0; i < n; ++i) sig[i] += 0.10 * std::sin(2.0 * kPi * bff_hz * t[i]);
        }
        if (gmf_hz < 0.45 * fs) {
            for (std::size_t i = 0; i < n; ++i) sig[i] += 0.12 * std::sin(2.0 * kPi * gmf_hz * t[i]);
        }
    } else if ((sys_type == "pumps_compressors" || sys_type == "steering_gear") && vp_hz < 0.45 * fs) {
        const double vp_to_a = 2.0 * kPi * vp_hz / 1000.0;
        for (std::size_t i = 0; i < n; ++i) sig[i] += (0.35 * vp_to_a) * std::sin(2.0 * kPi * vp_hz * t[i]);
    }

    if (mode == "normal") {
        return sig;
    }

    const double sqrt2 = std::sqrt(2.0);
    if (mode == "imbalance") {
        const double target_vel_mms = 1.5 + 14.5 * sev;
        const double amp_acc = target_vel_mms * v_to_a * sqrt2;
        for (std::size_t i = 0; i < n; ++i) {
            sig[i] += amp_acc * std::sin(2.0 * kPi * rot_hz * t[i]);
            if (2.0 * rot_hz < 0.45 * fs) {
                sig[i] += (0.18 * amp_acc) * std::sin(2.0 * kPi * 2.0 * rot_hz * t[i]);
            }
        }
    } else if (mode == "misalignment") {
        const double target_vel_2x = 1.4 + 13.0 * sev;
        const double amp_2x = target_vel_2x * (2.0 * v_to_a) * sqrt2;
        const double amp_1x = 0.55 * target_vel_2x * v_to_a * sqrt2;
        for (std::size_t i = 0; i < n; ++i) {
            sig[i] += amp_1x * std::sin(2.0 * kPi * rot_hz * t[i]);
            if (2.0 * rot_hz < 0.45 * fs) {
                sig[i] += amp_2x * std::sin(2.0 * kPi * 2.0 * rot_hz * t[i] + 0.4);
            }
            if (3.0 * rot_hz < 0.45 * fs) {
                sig[i] += (0.35 * amp_2x) * std::sin(2.0 * kPi * 3.0 * rot_hz * t[i]);
            }
        }
    } else if (mode == "bearing") {
        const double bpfo_hz = std::min(rot_hz * profile.bearing_factors.bpfo, 0.38 * fs);
        const double carrier_hz = std::min(620.0, 0.38 * fs);
        const std::size_t period_samples = static_cast<std::size_t>(std::max(static_cast<int>(std::llround(fs / std::max(bpfo_hz, 2.0))), 6));

        std::vector<double> impulses(n, 0.0);
        std::uniform_int_distribution<int> jit_dist(-1, 1);
        std::normal_distribution<double> norm_unit(0.0, 1.0);
        for (std::size_t idx = 0; idx < n; idx += period_samples) {
            const int jitter = jit_dist(rng);
            const long long pos_ll = std::clamp(static_cast<long long>(idx) + jitter, 0LL, static_cast<long long>(n - 1));
            impulses[static_cast<std::size_t>(pos_ll)] = 1.0 + 0.25 * norm_unit(rng);
        }

        const std::size_t decay_len = static_cast<std::size_t>(std::max(static_cast<int>(fs * 0.004), 8));
        std::vector<double> kernel(decay_len);
        for (std::size_t k = 0; k < decay_len; ++k) {
            const double dt_d = 0.004 * (static_cast<double>(k) / static_cast<double>(decay_len - 1));
            kernel[k] = std::exp(-dt_d * 1350.0) * std::sin(2.0 * kPi * carrier_hz * dt_d);
        }
        auto impact_train = convolve_same(impulses, kernel);
        const double impact_gain = 1.8 + 16.0 * std::pow(sev, 1.25);
        const double late_vel = 0.5 + 11.0 * std::pow(sev, 1.6);

        for (std::size_t i = 0; i < n; ++i) {
            sig[i] += impact_gain * impact_train[i];
            sig[i] += (late_vel * v_to_a * sqrt2) * std::sin(2.0 * kPi * rot_hz * t[i]);
            if (2.0 * rot_hz < 0.45 * fs) {
                sig[i] += (0.45 * late_vel * v_to_a) * std::sin(2.0 * kPi * 2.0 * rot_hz * t[i]);
            }
        }
    } else if (mode == "cavitation") {
        const double mod_hz = (sys_type == "pumps_compressors" || sys_type == "steering_gear") ? vp_hz : bff_hz;
        const double carrier_hz = std::min(520.0, 0.36 * fs);
        const double cav_amp = 0.7 + 7.0 * sev;
        std::normal_distribution<double> norm_unit(0.0, 1.0);
        for (std::size_t i = 0; i < n; ++i) {
            const double hf_band = norm_unit(rng);
            const double mod = 0.65 + 0.35 * std::sin(2.0 * kPi * mod_hz * t[i]);
            const double carrier = std::sin(2.0 * kPi * carrier_hz * t[i]);
            sig[i] += cav_amp * mod * (0.45 * carrier + 0.55 * hf_band);
        }
    } else if (mode == "looseness") {
        const double base_v = 1.2 + 11.0 * sev;
        constexpr std::pair<double, double> kHarms[] = {
            {0.5, 0.35}, {1.0, 0.8}, {2.0, 0.75}, {3.0, 0.65}, {4.0, 0.5}
        };
        for (const auto& [mult, weight] : kHarms) {
            const double freq_m = mult * rot_hz;
            if (freq_m < 0.45 * fs) {
                const double amp = base_v * weight * mult * v_to_a;
                for (std::size_t i = 0; i < n; ++i) {
                    sig[i] += amp * std::sin(2.0 * kPi * freq_m * t[i] + mult);
                }
            }
        }
    } else if (mode == "cylinder_misfire") {
        const double v_05x = 1.2 + 8.5 * sev;
        const double v_15x = 0.7 + 4.8 * sev;
        const double v_25x = 0.4 + 2.6 * sev;
        const double v_fire = 1.0 + 7.5 * sev;
        const double v_1x = 0.45 + 2.2 * sev;
        const double fire_to_a = 2.0 * kPi * firing_hz / 1000.0;

        for (std::size_t i = 0; i < n; ++i) {
            sig[i] += (v_1x * v_to_a * sqrt2) * std::sin(2.0 * kPi * rot_hz * t[i] + 0.2);
            if (0.5 * rot_hz < 0.45 * fs) {
                sig[i] += (v_05x * (0.5 * v_to_a) * sqrt2) * std::sin(2.0 * kPi * 0.5 * rot_hz * t[i] + 0.7);
            }
            if (1.5 * rot_hz < 0.45 * fs) {
                sig[i] += (v_15x * (1.5 * v_to_a) * sqrt2) * std::sin(2.0 * kPi * 1.5 * rot_hz * t[i] + 1.1);
            }
            if (2.5 * rot_hz < 0.45 * fs) {
                sig[i] += (v_25x * (2.5 * v_to_a) * sqrt2) * std::sin(2.0 * kPi * 2.5 * rot_hz * t[i] + 0.3);
            }
            if (firing_hz < 0.45 * fs) {
                sig[i] += (v_fire * fire_to_a * sqrt2) * std::sin(2.0 * kPi * firing_hz * t[i]);
            }
        }
    } else if (mode == "gear_wear") {
        const double gmf_use = std::min(gmf_hz, 0.40 * fs);
        const double amp_gmf_acc = 1.8 + 16.0 * sev;
        const double wear_1x_vel = 0.8 + 7.5 * sev;
        if (gmf_use > 0.0) {
            for (std::size_t i = 0; i < n; ++i) {
                sig[i] += amp_gmf_acc * std::sin(2.0 * kPi * gmf_use * t[i]);
                for (const auto& [sb_mult, sb_w] : {std::pair{1.0, 0.38}, std::pair{2.0, 0.16}}) {
                    const double f_lo = gmf_use - sb_mult * rot_hz;
                    const double f_hi = gmf_use + sb_mult * rot_hz;
                    if (f_lo > 2.0) sig[i] += (sb_w * amp_gmf_acc) * std::sin(2.0 * kPi * f_lo * t[i] + 0.5);
                    if (f_hi < 0.46 * fs) sig[i] += (sb_w * amp_gmf_acc) * std::sin(2.0 * kPi * f_hi * t[i] + 1.0);
                }
                if (2.0 * gmf_use < 0.46 * fs) {
                    sig[i] += (0.45 * amp_gmf_acc) * std::sin(2.0 * kPi * 2.0 * gmf_use * t[i] + 0.3);
                }
            }
        }
        for (std::size_t i = 0; i < n; ++i) {
            sig[i] += (wear_1x_vel * v_to_a * sqrt2) * std::sin(2.0 * kPi * rot_hz * t[i] + 0.2);
        }
    } else if (mode == "gear_tooth_crack") {
        const double carrier_hz = std::min(680.0, 0.38 * fs);
        const std::size_t period_samples = static_cast<std::size_t>(std::max(static_cast<int>(std::llround(fs / std::max(rot_hz, 1.0))), 8));
        std::vector<double> impulses(n, 0.0);
        std::normal_distribution<double> norm_unit(0.0, 1.0);
        for (std::size_t idx = 0; idx < n; idx += period_samples) {
            impulses[idx] = 1.0 + 0.12 * norm_unit(rng);
        }

        const std::size_t decay_len = static_cast<std::size_t>(std::max(static_cast<int>(fs * 0.0045), 8));
        std::vector<double> kernel(decay_len);
        for (std::size_t k = 0; k < decay_len; ++k) {
            const double dt_d = 0.0045 * (static_cast<double>(k) / static_cast<double>(decay_len - 1));
            kernel[k] = std::exp(-dt_d * 900.0) * std::cos(2.0 * kPi * carrier_hz * dt_d);
        }
        auto impact_train = convolve_same(impulses, kernel);
        const double impact_gain = 4.5 + 20.0 * std::pow(sev, 1.15);
        const double gmf_use = std::min(gmf_hz, 0.40 * fs);
        const double crack_1x_vel = 0.8 + 8.5 * std::pow(sev, 1.3);

        for (std::size_t i = 0; i < n; ++i) {
            sig[i] += impact_gain * impact_train[i];
            if (gmf_use > 0.0) {
                const double mod_1x = 1.0 + 0.75 * std::sin(2.0 * kPi * rot_hz * t[i]);
                sig[i] += (0.5 + 1.8 * sev) * mod_1x * std::sin(2.0 * kPi * gmf_use * t[i]);
            }
            sig[i] += (crack_1x_vel * v_to_a * sqrt2) * std::sin(2.0 * kPi * rot_hz * t[i] + 0.4);
        }
    } else if (mode == "hydraulic_pulsation") {
        const double vp_use = std::min(vp_hz, 0.42 * fs);
        const double vp_to_a = 2.0 * kPi * vp_use / 1000.0;
        const double target_vel_vp = 1.8 + 10.5 * sev;
        const double amp_vp = target_vel_vp * vp_to_a * sqrt2;
        for (std::size_t i = 0; i < n; ++i) {
            sig[i] += amp_vp * std::sin(2.0 * kPi * vp_use * t[i] + 0.3);
            if (2.0 * vp_use < 0.46 * fs) {
                sig[i] += (0.42 * (2.0 * vp_to_a) * target_vel_vp * sqrt2) * std::sin(2.0 * kPi * 2.0 * vp_use * t[i] + 0.8);
            }
            sig[i] += (0.4 * v_to_a * (1.0 + 2.0 * sev)) * std::sin(2.0 * kPi * rot_hz * t[i]);
        }
    } else if (mode == "electromagnetic_2f") {
        const double emf_hz = (100.0 < 0.45 * fs) ? 100.0 : (0.35 * fs);
        const double emf_to_a = 2.0 * kPi * emf_hz / 1000.0;
        const double target_vel_emf = 1.6 + 8.5 * sev;
        const double amp_emf = target_vel_emf * emf_to_a * sqrt2;
        for (std::size_t i = 0; i < n; ++i) {
            sig[i] += amp_emf * std::sin(2.0 * kPi * emf_hz * t[i] + 0.2);
            for (double sb : {-2.0 * rot_hz, 2.0 * rot_hz}) {
                const double f_sb = emf_hz + sb;
                if (f_sb > 5.0 && f_sb < 0.46 * fs) {
                    sig[i] += (0.28 * amp_emf) * std::sin(2.0 * kPi * f_sb * t[i] + 0.5);
                }
            }
            sig[i] += (0.5 * v_to_a * (1.0 + 2.5 * sev)) * std::sin(2.0 * kPi * rot_hz * t[i]);
        }
    }

    return sig;
}

std::vector<double> generate_sensor_signal(const std::vector<double>& t,
                                           double fs,
                                           double rpm,
                                           const std::string& mode,
                                           double severity,
                                           const std::string& sensor_key,
                                           const HardwareConfig& cfg,
                                           std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    return generate_sensor_signal(t, fs, rpm, mode, severity, sensor_key, cfg, rng);
}

MeasurementFrame generate_frame(const SimulationSettings& settings,
                                const HardwareConfig& cfg,
                                const std::string& timestamp_str,
                                std::optional<std::uint64_t> seed) {
    const double fs = cfg.sample_rate_hz;
    const std::size_t n = static_cast<std::size_t>(std::max(static_cast<int>(std::llround(fs * settings.duration_sec)), 256));
    std::vector<double> t(n);
    const double dt = settings.duration_sec / static_cast<double>(n);
    for (std::size_t i = 0; i < n; ++i) {
        t[i] = static_cast<double>(i) * dt;
    }

    std::uint64_t actual_seed = seed.has_value()
        ? *seed
        : static_cast<std::uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
    std::mt19937_64 rng(actual_seed);

    MeasurementFrame frame;
    frame.time_sec = t;
    frame.rpm = settings.rpm;
    frame.power_kw = settings.power_kw;
    frame.running_hours = settings.running_hours;
    frame.engine_room_temp = settings.engine_room_temp;
    frame.sample_rate_hz = fs;
    frame.vessel_mode = vessel_mode_to_string(cfg.vessel_mode);
    frame.timestamp = timestamp_str.empty() ? format_local_time(std::time(nullptr)) : timestamp_str;

    for (const char* k : kSensorKeys) {
        const std::string key(k);
        auto m_it = settings.fault_modes.find(key);
        const std::string mode = (m_it != settings.fault_modes.end()) ? m_it->second : "normal";
        auto s_it = settings.severities.find(key);
        const double sev = (s_it != settings.severities.end()) ? s_it->second : 0.1;

        double ch_rpm = cfg.get_channel_rpm(key, settings.rpm);
        if (settings.channel_rpms.has_value()) {
            auto r_it = settings.channel_rpms->find(key);
            if (r_it != settings.channel_rpms->end()) {
                ch_rpm = r_it->second;
            }
        }
        frame.channels[key] = generate_sensor_signal(t, fs, ch_rpm, mode, sev, key, cfg, rng);
        frame.channel_modes[key] = mode;
        frame.channel_rpms[key] = ch_rpm;
    }

    return frame;
}

std::vector<VoyageStep> simulate_voyage_progression(const SimulationSettings& base_settings,
                                                    const HardwareConfig& cfg,
                                                    int steps,
                                                    double hours_per_step,
                                                    const std::string& degrading_sensor,
                                                    const std::string& target_fault,
                                                    double start_severity,
                                                    double end_severity) {
    std::vector<VoyageStep> frames;
    if (steps <= 0) return frames;
    frames.reserve(static_cast<std::size_t>(steps));

    const std::time_t now_t = std::time(nullptr);
    const std::time_t start_t = now_t - static_cast<std::time_t>(std::llround(static_cast<double>(steps) * hours_per_step * 3600.0));
    std::mt19937_64 rng(42ULL);
    std::normal_distribution<double> norm_deg(0.0, 0.02);
    std::normal_distribution<double> norm_other(0.0, 0.015);

    const double rpm_jitter = std::max(2.0, std::min(8.0, 0.015 * base_settings.rpm));
    std::normal_distribution<double> norm_rpm(0.0, rpm_jitter);

    for (int idx = 0; idx < steps; ++idx) {
        const double frac = static_cast<double>(idx) / static_cast<double>(std::max(steps - 1, 1));
        const double prog = start_severity + (end_severity - start_severity) * std::pow(frac, 1.65);

        auto step_modes = base_settings.fault_modes;
        auto step_sevs = base_settings.severities;
        step_modes[degrading_sensor] = target_fault;
        step_sevs[degrading_sensor] = std::clamp(prog + norm_deg(rng), 0.02, 1.0);

        for (const char* k : kSensorKeys) {
            const std::string key(k);
            if (key != degrading_sensor) {
                step_sevs[key] = std::clamp(step_sevs[key] + norm_other(rng), 0.02, 0.95);
            }
        }

        const double step_rpm = std::clamp(base_settings.rpm + norm_rpm(rng), 60.0, 3000.0);
        const double step_hours = base_settings.running_hours + static_cast<double>(idx) * hours_per_step;
        const std::time_t step_tt = start_t + static_cast<std::time_t>(std::llround(static_cast<double>(idx) * hours_per_step * 3600.0));

        SimulationSettings s = base_settings;
        s.rpm = step_rpm;
        s.running_hours = step_hours;
        s.engine_room_temp = base_settings.engine_room_temp + 0.05 * static_cast<double>(idx);
        s.fault_modes = std::move(step_modes);
        s.severities = std::move(step_sevs);

        auto df = generate_frame(s, cfg, format_local_time(step_tt), 1000ULL + static_cast<std::uint64_t>(idx));
        frames.push_back({std::move(df), std::move(s)});
    }
    return frames;
}

double acceleration_to_adc_voltage(double acc_ms2, const HardwareConfig& cfg) {
    const double sens_v_per_g = std::max(cfg.sensor_sensitivity_mv_per_g, 1e-6) / 1000.0;
    return cfg.zero_offset_v + (acc_ms2 / kGToMs2) * sens_v_per_g;
}

std::int32_t adc_voltage_to_code24(double voltage_v, const HardwareConfig& cfg) {
    const double vref = std::max(cfg.adc_vref, 1e-6);
    const double gain = static_cast<double>(std::max(cfg.adc_gain, 1));
    const double raw = ((voltage_v - cfg.zero_offset_v) * gain / vref) * 8388607.0;
    const long long rounded = std::llround(raw);
    return static_cast<std::int32_t>(std::clamp(rounded, -8388608LL, 8388607LL));
}

std::int32_t acceleration_to_code24(double acc_ms2, const HardwareConfig& cfg) {
    return adc_voltage_to_code24(acceleration_to_adc_voltage(acc_ms2, cfg), cfg);
}

double code24_to_adc_voltage(std::int32_t code24, const HardwareConfig& cfg) {
    const double vref = std::max(cfg.adc_vref, 1e-6);
    const double gain = static_cast<double>(std::max(cfg.adc_gain, 1));
    return cfg.zero_offset_v + (static_cast<double>(code24) / 8388607.0) * (vref / gain);
}

double code24_to_acceleration(std::int32_t code24, const HardwareConfig& cfg) {
    const double v_meas = code24_to_adc_voltage(code24, cfg);
    const double sens_v_per_g = std::max(cfg.sensor_sensitivity_mv_per_g, 1e-6) / 1000.0;
    return ((v_meas - cfg.zero_offset_v) / sens_v_per_g) * kGToMs2;
}

std::vector<std::int32_t> quantize_signal_to_code24(const std::vector<double>& acc_ms2,
                                                    const HardwareConfig& cfg) {
    std::vector<std::int32_t> codes(acc_ms2.size());
    for (std::size_t i = 0; i < acc_ms2.size(); ++i) {
        codes[i] = acceleration_to_code24(acc_ms2[i], cfg);
    }
    return codes;
}

std::vector<double> reconstruct_signal_from_code24(const std::vector<std::int32_t>& codes,
                                                   const HardwareConfig& cfg) {
    std::vector<double> acc(codes.size());
    for (std::size_t i = 0; i < codes.size(); ++i) {
        acc[i] = code24_to_acceleration(codes[i], cfg);
    }
    return acc;
}

} // namespace svg
