#pragma once

#include "svg_config.hpp"

#include <complex>
#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace svg {

struct Spectrum {
    std::vector<double> freqs;
    std::vector<double> amps;
};

struct DiagnosticResult {
    std::string sensor_key;
    std::string sensor_name;
    double fs = 0.0;
    double rpm = 0.0;
    double rot_freq_hz = 0.0;
    double rms_acc_ms2 = 0.0;
    double peak_acc_ms2 = 0.0;
    double crest_factor = 1.0;
    double kurtosis_val = 3.0;
    double rms_vel_mms = 0.0;
    double rms_vel_2_200 = 0.0;
    double rms_vel_hf_200_plus = 0.0;
    std::string iso_zone = "A";
    std::string iso_label;
    double amp_1x = 0.0;
    double amp_2x = 0.0;
    double amp_3x = 0.0;
    double amp_bff = 0.0;
    double amp_bpfo = 0.0;
    double amp_bpfi = 0.0;
    double env_bpfo = 0.0;
    double env_bpfi = 0.0;
    double hf_energy_ratio = 0.0;
    std::string dominant_fault;
    std::string fault_code = "normal";
    std::vector<std::string> recommendations;
    std::vector<double> freqs;
    std::vector<double> amps_acc;
    std::vector<double> amps_vel;
    std::vector<double> env_freqs;
    std::vector<double> env_amps;
    std::map<std::string, double> marker_freqs;
    std::string system_type = "main_engine";
    std::string iso_standard_ref = "ISO 20816 / ГОСТ ИСО 10816 / РМРС";
    IsoThresholds iso_zone_thresholds{1.8, 4.5, 11.2};
    double amp_sub_05x = 0.0;
    double amp_15x = 0.0;
    double amp_gmf = 0.0;
    double amp_gmf_acc = 0.0;
    double amp_gmf_sidebands = 0.0;
    double amp_firing = 0.0;
    double amp_vane_piston = 0.0;
    double amp_emf_2f = 0.0;
    double env_1x = 0.0;
    std::string characteristic_label = "BFF";
    double characteristic_freq_hz = 0.0;
    double characteristic_amp = 0.0;
};

// Arbitrary-length FFT / IFFT / RFFT (Radix-2 Cooley-Tukey + Bluestein CZT)
std::vector<std::complex<double>> fft_complex(const std::vector<std::complex<double>>& x);
std::vector<std::complex<double>> ifft_complex(const std::vector<std::complex<double>>& X);
std::vector<std::complex<double>> rfft(const std::vector<double>& x);
std::vector<double> rfftfreq(std::size_t n, double d);

// Core DSP building blocks
Spectrum compute_spectrum(const std::vector<double>& signal, double fs);
std::vector<double> integrate_to_velocity_mms(const std::vector<double>& freqs,
                                              const std::vector<double>& amps_ms2,
                                              double f_min = 2.0);
double band_rms(const std::vector<double>& freqs,
                const std::vector<double>& amps,
                double f_low,
                double f_high);
double peak_near(const std::vector<double>& freqs,
                 const std::vector<double>& amps,
                 double target_hz,
                 double tol_ratio = 0.06,
                 double min_tol_hz = 1.5);

std::vector<double> butter_bandpass_filtfilt(const std::vector<double>& signal,
                                             int order,
                                             double lowcut_hz,
                                             double highcut_hz,
                                             double fs);
std::vector<std::complex<double>> hilbert_analytic(const std::vector<double>& x);
Spectrum compute_envelope(const std::vector<double>& signal, double fs);

double compute_kurtosis_pearson(const std::vector<double>& signal);

// Full 9-channel marine diagnostic contour
DiagnosticResult analyze_signal(const std::vector<double>& signal,
                                const std::string& sensor_key,
                                double rpm,
                                double fs,
                                const HardwareConfig& cfg);

} // namespace svg
