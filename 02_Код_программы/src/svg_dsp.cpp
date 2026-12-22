#include "svg_dsp.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <utility>

namespace svg {

namespace {

constexpr double kPi = 3.1415926535897932384626433832795;

bool is_power_of_two(std::size_t n) {
    return n > 0 && (n & (n - 1)) == 0;
}

std::size_t next_power_of_two(std::size_t n) {
    std::size_t p = 1;
    while (p < n) {
        p <<= 1;
    }
    return p;
}

void fft_radix2_inplace(std::vector<std::complex<double>>& a, bool inverse) {
    const std::size_t n = a.size();
    if (n <= 1) return;

    // Bit-reversal permutation
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) {
            j ^= bit;
        }
        j ^= bit;
        if (i < j) {
            std::swap(a[i], a[j]);
        }
    }

    const double sign = inverse ? 1.0 : -1.0;
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const double ang = sign * 2.0 * kPi / static_cast<double>(len);
        const std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            const std::size_t half = len >> 1;
            for (std::size_t j = 0; j < half; ++j) {
                const std::complex<double> u = a[i + j];
                const std::complex<double> v = a[i + j + half] * w;
                a[i + j] = u + v;
                a[i + j + half] = u - v;
                w *= wlen;
            }
        }
    }

    if (inverse) {
        const double inv_n = 1.0 / static_cast<double>(n);
        for (auto& v : a) {
            v *= inv_n;
        }
    }
}

std::vector<std::complex<double>> poly_from_roots(const std::vector<std::complex<double>>& roots) {
    std::vector<std::complex<double>> coeffs = {std::complex<double>(1.0, 0.0)};
    for (const auto& r : roots) {
        std::vector<std::complex<double>> next(coeffs.size() + 1, std::complex<double>(0.0, 0.0));
        for (std::size_t i = 0; i < coeffs.size(); ++i) {
            next[i] += coeffs[i];
            next[i + 1] -= r * coeffs[i];
        }
        coeffs = std::move(next);
    }
    return coeffs;
}

void design_butter_bandpass(int order, double wn_low, double wn_high,
                            std::vector<double>& b_out, std::vector<double>& a_out) {
    // Equivalent to scipy.signal.butter(order, [wn_low, wn_high], btype='band')
    // 1. Analog lowpass prototype (buttap)
    std::vector<std::complex<double>> p_lp;
    p_lp.reserve(static_cast<std::size_t>(order));
    for (int k = 0; k < order; ++k) {
        int m = -order + 1 + 2 * k;
        double ang = kPi * static_cast<double>(m) / (2.0 * static_cast<double>(order));
        p_lp.emplace_back(-std::cos(ang), -std::sin(ang));
    }

    // 2. Pre-warp frequencies (fs_norm = 2.0 => fs2 = 4.0)
    const double fs_warp = 2.0;
    const double w_low = 2.0 * fs_warp * std::tan(kPi * wn_low / fs_warp);
    const double w_high = 2.0 * fs_warp * std::tan(kPi * wn_high / fs_warp);
    const double bw = w_high - w_low;
    const double wo = std::sqrt(w_low * w_high);

    // 3. LP -> BP transformation (lp2bp_zpk)
    std::vector<std::complex<double>> p_bp;
    p_bp.reserve(static_cast<std::size_t>(2 * order));
    for (const auto& p : p_lp) {
        std::complex<double> p_half = p * (bw * 0.5);
        std::complex<double> rad = std::sqrt(p_half * p_half - std::complex<double>(wo * wo, 0.0));
        p_bp.push_back(p_half + rad);
        p_bp.push_back(p_half - rad);
    }
    double k_bp = std::pow(bw, static_cast<double>(order));

    // 4. Bilinear transform (fs = 2.0 => fs2 = 4.0)
    const double fs2 = 4.0;
    std::vector<std::complex<double>> z_d;
    z_d.reserve(static_cast<std::size_t>(2 * order));
    for (int i = 0; i < order; ++i) {
        z_d.emplace_back(1.0, 0.0);
    }
    for (int i = 0; i < order; ++i) {
        z_d.emplace_back(-1.0, 0.0);
    }

    std::vector<std::complex<double>> p_d;
    p_d.reserve(p_bp.size());
    std::complex<double> denom_prod(1.0, 0.0);
    for (const auto& p : p_bp) {
        denom_prod *= (fs2 - p);
        p_d.push_back((fs2 + p) / (fs2 - p));
    }
    const double num_prod = std::pow(fs2, static_cast<double>(order));
    const double k_d = k_bp * (std::complex<double>(num_prod, 0.0) / denom_prod).real();

    // 5. ZPK -> TF
    auto b_c = poly_from_roots(z_d);
    auto a_c = poly_from_roots(p_d);

    b_out.resize(b_c.size());
    a_out.resize(a_c.size());
    for (std::size_t i = 0; i < b_c.size(); ++i) {
        b_out[i] = k_d * b_c[i].real();
    }
    for (std::size_t i = 0; i < a_c.size(); ++i) {
        a_out[i] = a_c[i].real();
    }
}

std::vector<double> compute_lfilter_zi(const std::vector<double>& b, const std::vector<double>& a) {
    // Closed-form exact solution of (I - A) * zi = B for Direct Form II Transposed
    const std::size_t m = std::max(a.size(), b.size());
    if (m <= 1) return {};
    const std::size_t n = m - 1;

    std::vector<double> bn(m, 0.0);
    std::vector<double> an(m, 0.0);
    for (std::size_t i = 0; i < b.size(); ++i) bn[i] = b[i] / a[0];
    for (std::size_t i = 0; i < a.size(); ++i) an[i] = a[i] / a[0];

    std::vector<double> rhs(n, 0.0);
    double sum_rhs = 0.0;
    double sum_a = 0.0;
    for (std::size_t k = 0; k < n; ++k) {
        rhs[k] = bn[k + 1] - an[k + 1] * bn[0];
        sum_rhs += rhs[k];
        sum_a += an[k + 1];
    }

    std::vector<double> zi(n, 0.0);
    const double denom = 1.0 + sum_a;
    zi[0] = (std::abs(denom) > 1e-15) ? (sum_rhs / denom) : 0.0;
    double next_z = 0.0;
    for (std::size_t k = n; k-- > 1;) {
        zi[k] = rhs[k] - an[k + 1] * zi[0] + next_z;
        next_z = zi[k];
    }
    return zi;
}

std::vector<double> run_lfilter(const std::vector<double>& b,
                                const std::vector<double>& a,
                                const std::vector<double>& x,
                                const std::vector<double>& zi_init) {
    const std::size_t n_order = zi_init.size();
    std::vector<double> z = zi_init;
    std::vector<double> y(x.size(), 0.0);
    if (n_order == 0) {
        const double gain = b[0] / a[0];
        for (std::size_t i = 0; i < x.size(); ++i) y[i] = gain * x[i];
        return y;
    }

    for (std::size_t i = 0; i < x.size(); ++i) {
        const double xi = x[i];
        const double yi = b[0] * xi + z[0];
        y[i] = yi;
        for (std::size_t k = 0; k + 1 < n_order; ++k) {
            z[k] = b[k + 1] * xi + z[k + 1] - a[k + 1] * yi;
        }
        z[n_order - 1] = b[n_order] * xi - a[n_order] * yi;
    }
    return y;
}

double compute_median(std::vector<double> vals) {
    if (vals.empty()) return 0.0;
    const std::size_t mid = vals.size() / 2;
    std::nth_element(vals.begin(), vals.begin() + static_cast<std::ptrdiff_t>(mid), vals.end());
    double m = vals[mid];
    if (vals.size() % 2 == 0) {
        std::nth_element(vals.begin(), vals.begin() + static_cast<std::ptrdiff_t>(mid - 1), vals.end());
        m = 0.5 * (m + vals[mid - 1]);
    }
    return m;
}

std::pair<std::string, std::vector<std::string>> build_recommendations(const std::string& fault_code,
                                                                       const std::string& system_type) {
    const bool is_azipod = (system_type.rfind("azipod_", 0) == 0);
    if (fault_code == "electromagnetic_2f") {
        return {
            "Электромагнитная вибрация статора ВРК (рост 2f = 100 Гц и боковых полос)",
            {
                "Проверить воздушный зазор статор–ротор тягового электродвигателя внутри гондолы Azipod.",
                "Проверить симметрию фазных токов, изоляцию обмоток и контактные кольца токосъёмника (Slip Ring).",
                "Оценить состояние шпоночных соединений и затяжку статорного пакета на опоре NDE.",
            }
        };
    }
    if (fault_code == "gear_tooth_crack") {
        return {
            "Скол / трещина зуба шестерни (ударная модуляция GMF на частоте 1X)",
            {
                "Немедленно снизить нагрузку на передачу и выполнить бороскопический осмотр зубчатого венца.",
                "Проверить магнитные пробки / фильтры масляной системы редуктора на наличие крупных металлических частиц.",
                "Проверить пятно контакта, боковой зазор и целостность зубьев шестерни и колеса.",
            }
        };
    }
    if (fault_code == "bearing") {
        if (is_azipod) {
            return {
                "Дефект подшипника гондолы Azipod (ударные импульсы BPFO/BPFI)",
                {
                    "Проверить состояние смазки и уплотнений упорного (NDE) / гребного (DE) подшипников ВРК, взять пробу масла.",
                    "Контролировать рост огибающей BPFO/BPFI и температуру узла в системе FAG ProCheck.",
                    "При приближении к Main Alarm (7.1 мм/с) ограничить мощность ВРК и запланировать доковую/водолазную ревизию.",
                }
            };
        }
        return {
            "Дефект подшипникового узла (ударные импульсы / огибающая)",
            {
                "Проверить состояние смазки и наличие металлической стружки / продуктов износа.",
                "Контролировать уровень огибающей на частотах BPFO/BPFI и нагрев подшипникового узла.",
                "Запланировать ревизию и замену подшипника на ближайшей стоянке.",
            }
        };
    }
    if (fault_code == "gear_wear") {
        return {
            "Износ / питтинг зубьев зубчатой передачи (рост гармоник GMF и боковых полос)",
            {
                "Выполнить ревизию зубчатого зацепления, проверить пятно контакта и выработку профиля зубьев.",
                "Проверить состояние смазочного слоя и центровку входного/выходного валов редуктора.",
                "Участить контроль амплитуд GMF и боковых полос GMF ± 1X.",
            }
        };
    }
    if (fault_code == "hydraulic_pulsation") {
        if (system_type == "steering_gear") {
            return {
                "Пульсация плунжеров / гидропривода рулевой машины (рост PPF)",
                {
                    "Проверить гидронасос рулевой машины, плунжерную группу и распределительные золотники.",
                    "Удалить воздух из гидросистемы, проверить кавитацию на всасывании и уплотнения цилиндров.",
                    "Осмотреть демпферы пульсаций давления и крепление гидроагрегата к фундаменту.",
                }
            };
        }
        return {
            "Лопастная / плунжерная гидропульсация насосного агрегата (рост VPF / PPF)",
            {
                "Проверить рабочее колесо, направляющий аппарат и зазоры в уплотнительных кольцах насоса.",
                "Убедиться в отсутствии завоздушивания всасывающей магистрали и резонанса трубопровода.",
                "Проверить равномерность подачи и состояние клапанной группы (для поршневых компрессоров/насосов).",
            }
        };
    }
    if (fault_code == "cylinder_misfire") {
        return {
            "Несимметрия рабочих циклов / пропуск вспышки в цилиндрах (0.5X + FIRING)",
            {
                "Выполнить диагностику топливной аппаратуры (ТНВД, форсунки) для выявления цилиндра с нарушенным сгоранием.",
                "Проверить компрессию, газораспределительный механизм и регулировку тепловых зазоров клапанов.",
                "Оценить динамику субгармоники 0.5X и полупорядковых составляющих (1.5X) после балансировки цикловой подачи.",
            }
        };
    }
    if (fault_code == "cavitation") {
        if (is_azipod) {
            return {
                "Кавитация / гидродинамическая нагрузка винта Azipod (ВЧ-шум > 280 Гц + BFF)",
                {
                    "Снизить обороты ВРК или скорректировать угол перекладки колонки для выхода из кавитационного режима.",
                    "Выполнить водолазный осмотр лопастей винта и гондолы на наличие кавитационной эрозии, повреждений или намотки.",
                }
            };
        }
        if (system_type == "thruster") {
            return {
                "Кавитация лопастей подруливающего устройства (ВЧ-шум > 280 Гц)",
                {
                    "Скорректировать режим работы (обороты / шаг лопастей) подруливающего устройства для выхода из кавитации.",
                    "Проверить решетку туннеля и кромки лопастей винта ПУ на эрозию и посторонние предметы.",
                }
            };
        }
        if (system_type == "pumps_compressors" || system_type == "steering_gear") {
            return {
                "Кавитация / аэрация рабочей жидкости (высокочастотный ВЧ-шум > 280 Гц)",
                {
                    "Проверить подпор на всасыющем патрубке, чистоту приёмных фильтров и герметичность сальников.",
                    "Исключить подсос воздуха и дросселирование на всасывающей линии.",
                }
            };
        }
        return {
            "Кавитация гребного винта / высокочастотная турбулентность",
            {
                "Скорректировать режим (снизить обороты ГД / шаг винта при выходе из зоны кавитации).",
                "Проверить обтекание и состояние лопастей винта при осмотре.",
                "Оценить динамику ВЧ-составляющей (>280 Гц) при изменении осадки и скорости хода.",
            }
        };
    }
    if (fault_code == "misalignment") {
        return {
            "Расцентровка / несоосность валопровода и муфт (преобладает 2X)",
            {
                "Выполнить лазерную или часовую проверку соосности соединительной муфты и опорных узлов.",
                "Проверить тепловые деформации корпуса / фундамента и затяжку соединительных болтов.",
            }
        };
    }
    if (fault_code == "looseness") {
        return {
            "Механическое ослабление фундамента / люфт опоры (серия гармоник 1X–3X)",
            {
                "Проверить момент затяжки фундаментных и анкерных болтов агрегата.",
                "Провести визуальный осмотр амортизаторов, прокладок, подшипниковых щитов и рамы.",
            }
        };
    }
    if (fault_code == "imbalance") {
        return {
            "Дисбаланс вращающихся масс / ротора / винта (преобладает 1X)",
            {
                "Осмотреть ротор, маховик, муфту или лопасти винта на загрязнение, обрастание или механическое повреждение.",
                "При сохранении повышенной 1X выполнить динамическую балансировку узла.",
            }
        };
    }
    return {
        "Дефектов не выявлено",
        {
            "Эксплуатация в штатном режиме.",
            "Продолжать периодический мониторинг вибропараметров и накопление базовой линии.",
        }
    };
}

} // namespace

std::vector<std::complex<double>> fft_complex(const std::vector<std::complex<double>>& x) {
    const std::size_t n = x.size();
    if (n == 0) return {};
    if (n == 1) return x;
    if (is_power_of_two(n)) {
        std::vector<std::complex<double>> out = x;
        fft_radix2_inplace(out, false);
        return out;
    }

    // Bluestein's Chirp-Z transform for arbitrary N
    const std::size_t m = next_power_of_two(2 * n - 1);
    const std::uint64_t two_n = 2ULL * static_cast<std::uint64_t>(n);

    std::vector<std::complex<double>> chirp(n);
    for (std::size_t k = 0; k < n; ++k) {
        std::uint64_t k2 = (static_cast<std::uint64_t>(k) * static_cast<std::uint64_t>(k)) % two_n;
        double ang = kPi * static_cast<double>(k2) / static_cast<double>(n);
        chirp[k] = std::complex<double>(std::cos(ang), -std::sin(ang));
    }

    std::vector<std::complex<double>> a(m, std::complex<double>(0.0, 0.0));
    std::vector<std::complex<double>> b(m, std::complex<double>(0.0, 0.0));
    b[0] = std::complex<double>(1.0, 0.0);
    for (std::size_t k = 0; k < n; ++k) {
        a[k] = x[k] * chirp[k];
        if (k > 0) {
            std::complex<double> conj_c = std::conj(chirp[k]);
            b[k] = conj_c;
            b[m - k] = conj_c;
        }
    }

    fft_radix2_inplace(a, false);
    fft_radix2_inplace(b, false);
    for (std::size_t i = 0; i < m; ++i) {
        a[i] *= b[i];
    }
    fft_radix2_inplace(a, true);

    std::vector<std::complex<double>> out(n);
    for (std::size_t k = 0; k < n; ++k) {
        out[k] = a[k] * chirp[k];
    }
    return out;
}

std::vector<std::complex<double>> ifft_complex(const std::vector<std::complex<double>>& X) {
    const std::size_t n = X.size();
    if (n == 0) return {};
    if (n == 1) return X;
    if (is_power_of_two(n)) {
        std::vector<std::complex<double>> out = X;
        fft_radix2_inplace(out, true);
        return out;
    }

    std::vector<std::complex<double>> conj_in(n);
    for (std::size_t i = 0; i < n; ++i) {
        conj_in[i] = std::conj(X[i]);
    }
    auto res = fft_complex(conj_in);
    const double inv_n = 1.0 / static_cast<double>(n);
    for (auto& v : res) {
        v = std::conj(v) * inv_n;
    }
    return res;
}

std::vector<std::complex<double>> rfft(const std::vector<double>& x) {
    const std::size_t n = x.size();
    if (n == 0) return {};
    std::vector<std::complex<double>> cx(n);
    for (std::size_t i = 0; i < n; ++i) {
        cx[i] = std::complex<double>(x[i], 0.0);
    }
    auto full = fft_complex(cx);
    full.resize(n / 2 + 1);
    return full;
}

std::vector<double> rfftfreq(std::size_t n, double d) {
    std::vector<double> freqs(n / 2 + 1, 0.0);
    if (n == 0 || d <= 0.0) return freqs;
    const double scale = 1.0 / (static_cast<double>(n) * d);
    for (std::size_t k = 0; k < freqs.size(); ++k) {
        freqs[k] = static_cast<double>(k) * scale;
    }
    return freqs;
}

Spectrum compute_spectrum(const std::vector<double>& signal, double fs) {
    const std::size_t n = signal.size();
    if (n < 16 || fs <= 0.0) {
        return {{0.0}, {0.0}};
    }

    double sum = 0.0;
    for (double v : signal) sum += v;
    const double mean = sum / static_cast<double>(n);

    std::vector<double> windowed(n);
    double win_sum = 0.0;
    const double denom = static_cast<double>(n - 1);
    for (std::size_t i = 0; i < n; ++i) {
        const double w = 0.5 * (1.0 - std::cos(2.0 * kPi * static_cast<double>(i) / denom));
        win_sum += w;
        windowed[i] = (signal[i] - mean) * w;
    }
    const double coherent_gain = win_sum / static_cast<double>(n);
    const double norm = 2.0 / (static_cast<double>(n) * coherent_gain);

    auto yf = rfft(windowed);
    auto xf = rfftfreq(n, 1.0 / fs);

    std::vector<double> amps(yf.size(), 0.0);
    for (std::size_t k = 1; k < yf.size(); ++k) {
        amps[k] = norm * std::abs(yf[k]);
    }
    amps[0] = 0.0;
    return {std::move(xf), std::move(amps)};
}

std::vector<double> integrate_to_velocity_mms(const std::vector<double>& freqs,
                                              const std::vector<double>& amps_ms2,
                                              double f_min) {
    const std::size_t n = std::min(freqs.size(), amps_ms2.size());
    std::vector<double> vel(n, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        if (freqs[i] >= f_min && freqs[i] > 0.0) {
            vel[i] = (amps_ms2[i] / (2.0 * kPi * freqs[i])) * 1000.0;
        }
    }
    return vel;
}

double band_rms(const std::vector<double>& freqs,
                const std::vector<double>& amps,
                double f_low,
                double f_high) {
    if (f_high <= f_low) return 0.0;
    const std::size_t n = std::min(freqs.size(), amps.size());
    double sum_sq = 0.0;
    bool any = false;
    for (std::size_t i = 0; i < n; ++i) {
        if (freqs[i] >= f_low && freqs[i] <= f_high) {
            sum_sq += 0.5 * amps[i] * amps[i];
            any = true;
        }
    }
    return any ? std::sqrt(sum_sq) : 0.0;
}

double peak_near(const std::vector<double>& freqs,
                 const std::vector<double>& amps,
                 double target_hz,
                 double tol_ratio,
                 double min_tol_hz) {
    if (target_hz <= 0.0 || freqs.empty() || amps.empty()) return 0.0;
    const double tol = std::max(target_hz * tol_ratio, min_tol_hz);
    const double f_lo = target_hz - tol;
    const double f_hi = target_hz + tol;
    const std::size_t n = std::min(freqs.size(), amps.size());
    double best = 0.0;
    bool any = false;
    for (std::size_t i = 0; i < n; ++i) {
        if (freqs[i] >= f_lo && freqs[i] <= f_hi) {
            if (!any || amps[i] > best) {
                best = amps[i];
                any = true;
            }
        }
    }
    return any ? best : 0.0;
}

std::vector<double> butter_bandpass_filtfilt(const std::vector<double>& signal,
                                             int order,
                                             double lowcut_hz,
                                             double highcut_hz,
                                             double fs) {
    const double nyq = 0.5 * fs;
    if (signal.size() < 4 || nyq <= 0.0 || lowcut_hz <= 0.0 || highcut_hz >= nyq || lowcut_hz >= highcut_hz) {
        return signal;
    }

    std::vector<double> b, a;
    design_butter_bandpass(order, lowcut_hz / nyq, highcut_hz / nyq, b, a);

    const std::size_t ntaps = std::max(a.size(), b.size());
    std::size_t padlen = 3 * ntaps; // 27 for order=4 bandpass (ntaps=9)
    if (signal.size() <= padlen) {
        padlen = signal.size() - 1;
    }

    // Odd extension (scipy.signal.filtfilt default)
    std::vector<double> ext;
    ext.reserve(signal.size() + 2 * padlen);
    const double x0 = signal.front();
    for (std::size_t i = padlen; i >= 1; --i) {
        ext.push_back(2.0 * x0 - signal[i]);
    }
    ext.insert(ext.end(), signal.begin(), signal.end());
    const double x_end = signal.back();
    for (std::size_t i = 1; i <= padlen; ++i) {
        ext.push_back(2.0 * x_end - signal[signal.size() - 1 - i]);
    }

    const auto zi = compute_lfilter_zi(b, a);
    std::vector<double> zi_fwd(zi.size());
    for (std::size_t k = 0; k < zi.size(); ++k) zi_fwd[k] = zi[k] * ext.front();
    auto y_fwd = run_lfilter(b, a, ext, zi_fwd);

    std::reverse(y_fwd.begin(), y_fwd.end());
    std::vector<double> zi_bwd(zi.size());
    for (std::size_t k = 0; k < zi.size(); ++k) zi_bwd[k] = zi[k] * y_fwd.front();
    auto y_bwd = run_lfilter(b, a, y_fwd, zi_bwd);
    std::reverse(y_bwd.begin(), y_bwd.end());

    return std::vector<double>(
        y_bwd.begin() + static_cast<std::ptrdiff_t>(padlen),
        y_bwd.begin() + static_cast<std::ptrdiff_t>(padlen + signal.size())
    );
}

std::vector<std::complex<double>> hilbert_analytic(const std::vector<double>& x) {
    const std::size_t n = x.size();
    if (n == 0) return {};
    std::vector<std::complex<double>> cx(n);
    for (std::size_t i = 0; i < n; ++i) {
        cx[i] = std::complex<double>(x[i], 0.0);
    }
    auto X = fft_complex(cx);
    if (n % 2 == 0) {
        for (std::size_t k = 1; k < n / 2; ++k) {
            X[k] *= 2.0;
        }
        for (std::size_t k = n / 2 + 1; k < n; ++k) {
            X[k] = std::complex<double>(0.0, 0.0);
        }
    } else {
        for (std::size_t k = 1; k < (n + 1) / 2; ++k) {
            X[k] *= 2.0;
        }
        for (std::size_t k = (n + 1) / 2; k < n; ++k) {
            X[k] = std::complex<double>(0.0, 0.0);
        }
    }
    return ifft_complex(X);
}

Spectrum compute_envelope(const std::vector<double>& signal, double fs) {
    const double nyq = 0.5 * fs;
    if (signal.size() < 64 || nyq <= 20.0) {
        return {{0.0}, {0.0}};
    }

    const double lowcut = std::min(350.0, nyq * 0.25);
    const double highcut = std::min(0.85 * nyq, (nyq > 950.0) ? 900.0 : nyq * 0.85);
    if (!(0.0 < lowcut && lowcut < highcut && highcut < nyq) || (highcut - lowcut <= 10.0)) {
        return {{0.0}, {0.0}};
    }

    double sum = 0.0;
    for (double v : signal) sum += v;
    const double mean = sum / static_cast<double>(signal.size());
    std::vector<double> sig(signal.size());
    for (std::size_t i = 0; i < signal.size(); ++i) {
        sig[i] = signal[i] - mean;
    }

    auto filtered = butter_bandpass_filtfilt(sig, 4, lowcut, highcut, fs);
    auto analytic = hilbert_analytic(filtered);

    std::vector<double> env(analytic.size());
    double env_sum = 0.0;
    for (std::size_t i = 0; i < analytic.size(); ++i) {
        env[i] = std::abs(analytic[i]);
        env_sum += env[i];
    }
    const double env_mean = env_sum / static_cast<double>(env.size());
    for (double& v : env) {
        v -= env_mean;
    }
    return compute_spectrum(env, fs);
}

double compute_kurtosis_pearson(const std::vector<double>& signal) {
    if (signal.size() <= 16) return 3.0;
    double sum = 0.0;
    for (double v : signal) sum += v;
    const double mean = sum / static_cast<double>(signal.size());

    double m2 = 0.0;
    double m4 = 0.0;
    for (double v : signal) {
        const double d = v - mean;
        const double d2 = d * d;
        m2 += d2;
        m4 += d2 * d2;
    }
    const double inv_n = 1.0 / static_cast<double>(signal.size());
    m2 *= inv_n;
    m4 *= inv_n;
    if (m2 <= 1e-18) return 3.0;
    return m4 / (m2 * m2);
}

DiagnosticResult analyze_signal(const std::vector<double>& signal,
                                const std::string& sensor_key,
                                double rpm,
                                double fs,
                                const HardwareConfig& cfg) {
    DiagnosticResult res;
    res.sensor_key = sensor_key;
    res.sensor_name = cfg.get_sensor_name(sensor_key);
    res.fs = fs;
    res.rpm = rpm;

    std::vector<double> sig = signal;
    if (!sig.empty()) {
        double sum = 0.0;
        for (double v : sig) sum += v;
        const double mean = sum / static_cast<double>(sig.size());
        for (double& v : sig) v -= mean;
    }

    const auto& profile = cfg.get_profile(sensor_key);
    res.system_type = profile.system_type;
    res.iso_standard_ref = profile.iso_standard_ref;
    res.iso_zone_thresholds = cfg.get_iso_thresholds(sensor_key);
    const double a_max = res.iso_zone_thresholds.a_max;
    const double b_max = res.iso_zone_thresholds.b_max;
    const double c_max = res.iso_zone_thresholds.c_max;

    if (!sig.empty()) {
        double sum_sq = 0.0;
        double peak = 0.0;
        for (double v : sig) {
            sum_sq += v * v;
            const double av = std::abs(v);
            if (av > peak) peak = av;
        }
        res.rms_acc_ms2 = std::sqrt(sum_sq / static_cast<double>(sig.size()));
        res.peak_acc_ms2 = peak;
    }
    res.crest_factor = (res.rms_acc_ms2 > 1e-9) ? (res.peak_acc_ms2 / res.rms_acc_ms2) : 1.0;
    res.kurtosis_val = (sig.size() > 16 && res.rms_acc_ms2 > 1e-9) ? compute_kurtosis_pearson(sig) : 3.0;

    const double rot_hz = std::max(rpm / 60.0, 0.5);
    res.rot_freq_hz = rot_hz;
    const double f_band_min = (cfg.is_azipod_mode() || rot_hz < 5.0) ? 1.0 : 2.0;

    auto spec = compute_spectrum(sig, fs);
    res.freqs = std::move(spec.freqs);
    res.amps_acc = std::move(spec.amps);
    res.amps_vel = integrate_to_velocity_mms(res.freqs, res.amps_acc, f_band_min);

    const double nyq = 0.48 * fs;
    res.rms_vel_2_200 = band_rms(res.freqs, res.amps_vel, f_band_min, std::min(200.0, nyq));
    res.rms_vel_mms = band_rms(res.freqs, res.amps_vel, f_band_min, std::min(1000.0, nyq));
    res.rms_vel_hf_200_plus = band_rms(res.freqs, res.amps_vel, 200.0, std::min(1000.0, nyq));

    if (res.rms_vel_mms <= a_max) {
        res.iso_zone = "A";
        res.iso_label = "Зона A (Отличное состояние)";
    } else if (res.rms_vel_mms <= b_max) {
        res.iso_zone = "B";
        res.iso_label = "Зона B (Допустимо для эксплуатации)";
    } else if (res.rms_vel_mms <= c_max) {
        res.iso_zone = "C";
        res.iso_label = "Зона C (Предупреждение — требуется ТО)";
    } else {
        res.iso_zone = "D";
        res.iso_label = "Зона D (Аварийный уровень!)";
    }

    const BearingFactors bf = cfg.get_bearing_factors(sensor_key);
    const double bpfo_hz = rot_hz * bf.bpfo;
    const double bpfi_hz = rot_hz * bf.bpfi;

    const double low_tol = (rot_hz < 6.0) ? std::max(0.35, 0.25 * rot_hz) : 1.5;

    res.amp_sub_05x = (0.5 * rot_hz < nyq) ? peak_near(res.freqs, res.amps_vel, 0.5 * rot_hz, 0.08, std::min(1.0, low_tol)) : 0.0;
    res.amp_1x = (rot_hz < nyq) ? peak_near(res.freqs, res.amps_vel, rot_hz, 0.06, low_tol) : 0.0;
    res.amp_15x = (1.5 * rot_hz < nyq) ? peak_near(res.freqs, res.amps_vel, 1.5 * rot_hz, 0.06, low_tol) : 0.0;
    res.amp_2x = (2.0 * rot_hz < nyq) ? peak_near(res.freqs, res.amps_vel, 2.0 * rot_hz, 0.06, low_tol) : 0.0;
    res.amp_3x = (3.0 * rot_hz < nyq) ? peak_near(res.freqs, res.amps_vel, 3.0 * rot_hz, 0.06, low_tol) : 0.0;
    res.amp_bpfo = (bpfo_hz < nyq) ? peak_near(res.freqs, res.amps_acc, bpfo_hz) : 0.0;
    res.amp_bpfi = (bpfi_hz < nyq) ? peak_near(res.freqs, res.amps_acc, bpfi_hz) : 0.0;

    auto env = compute_envelope(sig, fs);
    res.env_freqs = std::move(env.freqs);
    res.env_amps = std::move(env.amps);
    res.env_1x = (rot_hz < nyq) ? peak_near(res.env_freqs, res.env_amps, rot_hz) : 0.0;
    res.env_bpfo = (bpfo_hz < nyq) ? peak_near(res.env_freqs, res.env_amps, bpfo_hz) : 0.0;
    res.env_bpfi = (bpfi_hz < nyq) ? peak_near(res.env_freqs, res.env_amps, bpfi_hz) : 0.0;

    std::vector<double> env_gt10;
    for (std::size_t i = 0; i < res.env_freqs.size(); ++i) {
        if (res.env_freqs[i] > 10.0) env_gt10.push_back(res.env_amps[i]);
    }
    const double env_floor = env_gt10.empty() ? 0.01 : compute_median(std::move(env_gt10));
    const double env_snr = std::max(res.env_bpfo, res.env_bpfi) / std::max(env_floor, 1e-4);
    const double env_1x_snr = res.env_1x / std::max(env_floor, 1e-4);

    double gmf_hz = 0.0;
    res.characteristic_label = profile.characteristic_label;

    res.marker_freqs = {
        {"1X", rot_hz},
        {"2X", 2.0 * rot_hz},
        {"BPFO", bpfo_hz},
        {"BPFI", bpfi_hz},
    };

    const std::string& sys_type = res.system_type;
    if (sys_type == "main_engine") {
        const double firing_hz = rot_hz * (static_cast<double>(std::max(cfg.engine_cylinders, 1)) / (cfg.engine_strokes == 4 ? 2.0 : 1.0));
        const double bff_hz = rot_hz * static_cast<double>(std::max(cfg.propeller_blades, 1));
        res.amp_firing = (firing_hz < nyq) ? peak_near(res.freqs, res.amps_vel, firing_hz) : 0.0;
        res.amp_bff = (bff_hz < nyq) ? peak_near(res.freqs, res.amps_vel, bff_hz) : 0.0;
        res.characteristic_label = "FIRING";
        res.characteristic_freq_hz = firing_hz;
        res.characteristic_amp = res.amp_firing;
        res.marker_freqs["FIRING"] = firing_hz;
        res.marker_freqs["0.5X"] = 0.5 * rot_hz;
        res.marker_freqs["BFF"] = bff_hz;
    } else if (sys_type == "diesel_gen") {
        const double firing_hz = rot_hz * (static_cast<double>(std::max(cfg.dg_cylinders, 1)) / (cfg.dg_strokes == 4 ? 2.0 : 1.0));
        const double emf_2f_hz = 100.0;
        res.amp_firing = (firing_hz < nyq) ? peak_near(res.freqs, res.amps_vel, firing_hz) : 0.0;
        res.characteristic_label = "FIRING";
        res.characteristic_freq_hz = firing_hz;
        res.characteristic_amp = res.amp_firing;
        res.marker_freqs["FIRING"] = firing_hz;
        res.marker_freqs["0.5X"] = 0.5 * rot_hz;
        res.marker_freqs["EMF_2F"] = emf_2f_hz;
    } else if (sys_type == "gearbox") {
        gmf_hz = rot_hz * static_cast<double>(std::max(cfg.gearbox_pinion_teeth, 1));
        const double out_rot_hz = rot_hz / std::max(cfg.gearbox_ratio, 1.0);
        res.amp_gmf = (gmf_hz < nyq) ? peak_near(res.freqs, res.amps_vel, gmf_hz) : 0.0;
        res.amp_gmf_acc = (gmf_hz < nyq) ? peak_near(res.freqs, res.amps_acc, gmf_hz) : 0.0;
        const double sb_low = (gmf_hz - rot_hz > 0.0 && gmf_hz - rot_hz < nyq) ? peak_near(res.freqs, res.amps_acc, gmf_hz - rot_hz) : 0.0;
        const double sb_high = (gmf_hz + rot_hz < nyq) ? peak_near(res.freqs, res.amps_acc, gmf_hz + rot_hz) : 0.0;
        res.amp_gmf_sidebands = std::max(sb_low, sb_high);
        res.characteristic_label = "GMF";
        res.characteristic_freq_hz = gmf_hz;
        res.characteristic_amp = res.amp_gmf;
        res.marker_freqs["GMF"] = gmf_hz;
        res.marker_freqs["1X_OUT"] = out_rot_hz;
    } else if (sys_type == "thruster") {
        const double bff_hz = rot_hz * static_cast<double>(std::max(cfg.thruster_blades, 1));
        gmf_hz = rot_hz * static_cast<double>(std::max(cfg.thruster_bevel_teeth, 1));
        res.amp_bff = (bff_hz < nyq) ? peak_near(res.freqs, res.amps_vel, bff_hz) : 0.0;
        res.amp_gmf = (gmf_hz < nyq) ? peak_near(res.freqs, res.amps_vel, gmf_hz) : 0.0;
        res.amp_gmf_acc = (gmf_hz < nyq) ? peak_near(res.freqs, res.amps_acc, gmf_hz) : 0.0;
        const double sb_low = (gmf_hz - rot_hz > 0.0 && gmf_hz - rot_hz < nyq) ? peak_near(res.freqs, res.amps_acc, gmf_hz - rot_hz) : 0.0;
        const double sb_high = (gmf_hz + rot_hz < nyq) ? peak_near(res.freqs, res.amps_acc, gmf_hz + rot_hz) : 0.0;
        res.amp_gmf_sidebands = std::max(sb_low, sb_high);
        res.characteristic_label = "BFF";
        res.characteristic_freq_hz = bff_hz;
        res.characteristic_amp = res.amp_bff;
        res.marker_freqs["BFF"] = bff_hz;
        res.marker_freqs["GMF"] = gmf_hz;
    } else if (sys_type == "pumps_compressors") {
        const double vpf_hz = rot_hz * static_cast<double>(std::max(cfg.pump_vanes, 1));
        res.amp_vane_piston = (vpf_hz < nyq) ? peak_near(res.freqs, res.amps_vel, vpf_hz) : 0.0;
        res.characteristic_label = "VPF";
        res.characteristic_freq_hz = vpf_hz;
        res.characteristic_amp = res.amp_vane_piston;
        res.marker_freqs["VPF"] = vpf_hz;
    } else if (sys_type == "steering_gear") {
        const double ppf_hz = rot_hz * static_cast<double>(std::max(cfg.steering_pistons, 1));
        res.amp_vane_piston = (ppf_hz < nyq) ? peak_near(res.freqs, res.amps_vel, ppf_hz) : 0.0;
        res.characteristic_label = "PPF";
        res.characteristic_freq_hz = ppf_hz;
        res.characteristic_amp = res.amp_vane_piston;
        res.marker_freqs["PPF"] = ppf_hz;
    } else if (sys_type.rfind("azipod_", 0) == 0) {
        const double bff_hz = rot_hz * static_cast<double>(std::max(cfg.propeller_blades, 1));
        const double emf_2f_hz = 100.0;
        res.amp_bff = (bff_hz < nyq) ? peak_near(res.freqs, res.amps_vel, bff_hz, 0.06, std::min(1.0, low_tol * 1.5)) : 0.0;
        res.amp_emf_2f = (emf_2f_hz < nyq) ? peak_near(res.freqs, res.amps_vel, emf_2f_hz, 0.03, 1.5) : 0.0;
        res.characteristic_label = "BFF";
        res.characteristic_freq_hz = bff_hz;
        res.characteristic_amp = res.amp_bff;
        res.marker_freqs["BFF"] = bff_hz;
        res.marker_freqs["EMF_2F"] = emf_2f_hz;
    } else {
        const double bff_hz = rot_hz * static_cast<double>(std::max(cfg.propeller_blades, 1));
        res.amp_bff = (bff_hz < nyq) ? peak_near(res.freqs, res.amps_vel, bff_hz) : 0.0;
        res.characteristic_label = "BFF";
        res.characteristic_freq_hz = bff_hz;
        res.characteristic_amp = res.amp_bff;
        res.marker_freqs["BFF"] = bff_hz;
    }

    const double acc_total = band_rms(res.freqs, res.amps_acc, 2.0, nyq);
    const double acc_hf = band_rms(res.freqs, res.amps_acc, 280.0, nyq);
    res.hf_energy_ratio = (acc_total > 1e-9) ? (acc_hf / acc_total) : 0.0;

    const double acc_lf = band_rms(res.freqs, res.amps_acc, 2.0, std::min(280.0, nyq));
    std::vector<double> hf_amps;
    for (std::size_t i = 0; i < res.freqs.size(); ++i) {
        if (res.freqs[i] >= 280.0 && res.freqs[i] <= nyq) {
            hf_amps.push_back(res.amps_acc[i]);
        }
    }
    double acc_hf_broadband = acc_hf;
    if (hf_amps.size() > 16) {
        const std::size_t trim_count = std::min(std::max<std::size_t>(6, hf_amps.size() / 100), hf_amps.size() / 4);
        std::sort(hf_amps.begin(), hf_amps.end());
        double bb_sq = 0.0;
        for (std::size_t i = 0; i < hf_amps.size() - trim_count; ++i) {
            bb_sq += 0.5 * hf_amps[i] * hf_amps[i];
        }
        acc_hf_broadband = std::sqrt(bb_sq);
    }
    const double acc_total_bb = std::hypot(acc_lf, acc_hf_broadband);
    const double hf_bb_ratio = (acc_total_bb > 1e-9) ? (acc_hf_broadband / acc_total_bb) : 0.0;

    // Priority expert classifier matching dsp_diagnostics.py
    const bool gear_tooth_crack_hit =
        (sys_type == "gearbox" || sys_type == "thruster") &&
        gmf_hz > 0.0 &&
        res.env_1x > 0.22 &&
        env_1x_snr > 4.5 &&
        res.kurtosis_val > 3.8 &&
        res.env_1x >= 0.85 * std::max({res.env_bpfo, res.env_bpfi, 1e-6});

    const bool env_bearing_hit =
        !gear_tooth_crack_hit &&
        ((res.env_bpfo > 0.25) || (res.env_bpfi > 0.25)) &&
        (env_snr > 5.0);

    const bool gear_wear_hit =
        (sys_type == "gearbox" || sys_type == "thruster") &&
        gmf_hz > 0.0 &&
        (res.amp_gmf_acc > 1.4 || res.amp_gmf > 1.0) &&
        (res.amp_gmf_acc >= 0.45 * acc_hf || res.amp_gmf_sidebands > 0.25);

    const bool hydraulic_pulsation_hit =
        (sys_type == "pumps_compressors" || sys_type == "steering_gear") &&
        (res.amp_vane_piston > 1.15 && res.amp_vane_piston >= 1.1 * std::max(res.amp_1x, 0.2));

    const bool cylinder_misfire_hit =
        (sys_type == "main_engine" || sys_type == "diesel_gen") &&
        res.amp_sub_05x > 0.85 &&
        res.amp_firing > 0.55 &&
        res.amp_sub_05x >= 0.45 * std::max(res.amp_1x, 0.2) &&
        (res.amp_15x > 0.45 || res.amp_2x < 1.4 * std::max(res.amp_sub_05x, 0.2));

    const bool electromagnetic_2f_hit =
        (sys_type.rfind("azipod_", 0) == 0) &&
        (res.amp_emf_2f > 1.8) &&
        (res.amp_emf_2f >= 1.3 * std::max({res.amp_1x, res.amp_2x, 0.2})) &&
        !env_bearing_hit;

    const bool cavitation_hit =
        hf_bb_ratio > 0.52 &&
        acc_hf_broadband > 0.35 &&
        !env_bearing_hit &&
        !gear_wear_hit &&
        !gear_tooth_crack_hit &&
        !electromagnetic_2f_hit;

    const bool misalign_hit =
        (res.amp_2x > 1.6) &&
        (res.amp_2x >= 1.15 * std::max(res.amp_1x, 0.1)) &&
        (res.amp_2x >= 1.4 * std::max(res.amp_3x, 0.1));

    const bool looseness_hit =
        res.amp_1x > 1.2 &&
        res.amp_2x > 0.95 &&
        res.amp_3x > 0.75 &&
        res.amp_2x >= 0.25 * res.amp_1x &&
        res.amp_3x >= 0.20 * res.amp_1x &&
        !misalign_hit &&
        !cylinder_misfire_hit;

    const bool imbalance_hit =
        (res.amp_1x > 2.0) &&
        (res.amp_1x >= 1.35 * std::max(res.amp_2x, 0.1));

    if (gear_tooth_crack_hit) {
        res.fault_code = "gear_tooth_crack";
    } else if (env_bearing_hit) {
        res.fault_code = "bearing";
    } else if (gear_wear_hit) {
        res.fault_code = "gear_wear";
    } else if (hydraulic_pulsation_hit) {
        res.fault_code = "hydraulic_pulsation";
    } else if (cylinder_misfire_hit) {
        res.fault_code = "cylinder_misfire";
    } else if (electromagnetic_2f_hit) {
        res.fault_code = "electromagnetic_2f";
    } else if (cavitation_hit) {
        res.fault_code = "cavitation";
    } else if (misalign_hit) {
        res.fault_code = "misalignment";
    } else if (looseness_hit) {
        res.fault_code = "looseness";
    } else if (imbalance_hit || ((res.iso_zone == "C" || res.iso_zone == "D") && res.amp_1x > 1.6)) {
        res.fault_code = "imbalance";
    } else if (res.iso_zone == "C" || res.iso_zone == "D") {
        res.fault_code = "imbalance";
    } else {
        res.fault_code = "normal";
    }

    auto [dom_fault, recs] = build_recommendations(res.fault_code, sys_type);
    res.dominant_fault = std::move(dom_fault);
    res.recommendations = std::move(recs);
    if (res.fault_code == "imbalance" && !imbalance_hit && res.amp_1x <= 1.6 &&
        (res.iso_zone == "C" || res.iso_zone == "D")) {
        res.dominant_fault = "Повышенная широкополосная вибрация (требуется осмотр узла)";
        res.recommendations = {
            "Провести внеочередной осмотр узла в машинном отделении.",
            "Участить интервал снятия вибросигналов для контроля тренда.",
        };
    }

    return res;
}

} // namespace svg
