// Official SGP4 verification suite (Vallado, Crawford, Hujsak & Kelso, AIAA 2006-6753).
//
// Inputs (engine/tests/data/vallado, see third_party/vallado_sgp4/PROVENANCE.md):
//   SGP4-VER.TLE  - 33 test cases. Line 2 carries three extra fields after column 69: the
//                   start, stop and step times in minutes from epoch.
//   e/*.e         - TEME ephemerides from the official 2021 C++ driver, generated in AFSPC
//                   mode ('a'). Primary oracle.
//   tcppver.out   - Vallado C++ verification output shipped with python-sgp4 2.27, generated in
//                   improved mode ('i'). Secondary oracle covering all 33 cases.
//
// The two oracles differ only for case 23599 (by 0.96 km after t = 280.5 min), and that
// difference is reproduced exactly by switching our mode. This is how the generating mode of
// each file was established; see docs/math/sgp4-verification.md.
//
// For every case we check:
//   1. Parser equivalence: our TLE parsing and unit conversion give bit-identical sgp4init
//      inputs to Vallado's own twoline2rv.
//   2. Ephemeris agreement with both oracles, using the reference driver's time-stepping
//      rules (TestSGP4.cpp.reference), with each oracle compared in its own mode.
//   3. Error behaviour: propagation stops at exactly the step where the reference stopped.
//   4. Determinism: batch propagation equals one-at-a-time propagation bit for bit.

#include <astrovision/error.hpp>
#include <astrovision/sgp4.hpp>
#include <astrovision/tle.hpp>

#include <SGP4.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

using namespace astrovision;
namespace fs = std::filesystem;

namespace {

const fs::path kDataDir = fs::path(ASTROVISION_TEST_DATA_DIR) / "vallado";

// ---------------------------------------------------------------------------------------
// Tolerances (derivation in docs/math/sgp4-verification.md)
//
// Default: each component must agree to the oracle's printing precision, i.e. within half a
// unit in the last printed decimal (positions are printed to 1e-8 km, velocities to
// 1e-9 km/s), plus a slack for cross-toolchain arithmetic noise. The oracles were built
// with other compilers and C runtimes, whose sin/cos/atan2/pow differ by ulps; when the
// true value sits near a rounding boundary, that noise flips the last printed digit.
// Observed: 28057 vs tcppver.out at 5.027e-9 km, i.e. ~2.7e-11 km (~30 ulp at 7000 km)
// beyond the half unit. Slack: 1e-10 km (0.1 µm) and 1e-11 km/s.
//
// Long arcs (|t| > 1e5 min, ~70 days; only case 20413b at t ~ 1.84e6 min): the two reference
// files differ from *each other* by 1.21e-7 km, because transcendental library functions
// are not correctly rounded and differ by an ulp across C runtimes, and ulp-level phase
// errors grow over 2561 resonance-integrator steps. Position tolerance there: 2e-7 km.
// ---------------------------------------------------------------------------------------
constexpr double kPositionPrintTolKm = 0.5e-8 + 1e-10;
constexpr double kVelocityPrintTolKmS = 0.5e-9 + 1e-11;
constexpr double kLongArcThresholdMin = 1e5;
constexpr double kLongArcPositionTolKm = 2e-7;

/// Cases whose element lines were edited by hand to trigger error codes; their checksums are
/// deliberately wrong. Every other case must pass checksum verification.
bool is_hand_edited_error_case(std::uint32_t catnum) {
    return catnum == 33333 || catnum == 33334 || catnum == 33335;
}

/// 33334 fails SGP4 initialisation at epoch (error 3). See the EpochFailureCase test.
constexpr std::uint32_t kEpochFailureCase = 33334;

struct VerificationCase {
    int index{};       // order in SGP4-VER.TLE
    std::string line1; // full line as in the file
    std::string line2; // full line including the start/stop/step trailer
    double start_min{};
    double stop_min{};
    double step_min{};
    std::uint32_t catnum{};
    std::string name; // e.g. "20413b" for the second occurrence
};

struct RefRow {
    double t_min;
    Vec3 r;
    Vec3 v;
};

std::string strip_cr(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n')) {
        s.pop_back();
    }
    return s;
}

std::vector<VerificationCase> load_cases() {
    std::ifstream in(kDataDir / "SGP4-VER.TLE");
    if (!in) {
        throw std::runtime_error("cannot open SGP4-VER.TLE in " + kDataDir.string());
    }
    std::vector<VerificationCase> cases;
    std::map<std::uint32_t, int> seen;
    std::string line;
    std::string pending1;
    while (std::getline(in, line)) {
        line = strip_cr(line);
        if (line.empty() || line[0] == '#') {
            continue;
        }
        if (line[0] == '1') {
            pending1 = line;
            continue;
        }
        if (line[0] != '2' || pending1.empty()) {
            throw std::runtime_error("unexpected line in SGP4-VER.TLE: " + line);
        }
        VerificationCase c;
        c.index = static_cast<int>(cases.size());
        c.line1 = pending1;
        c.line2 = line;
        std::istringstream trailer(line.substr(69));
        trailer.imbue(std::locale::classic());
        trailer >> c.start_min >> c.stop_min >> c.step_min;
        if (!trailer) {
            throw std::runtime_error("missing start/stop/step trailer: " + line);
        }
        c.catnum = decode_alpha5(line.substr(2, 5));
        const int occurrence = ++seen[c.catnum];
        std::ostringstream name;
        name << std::setw(5) << std::setfill('0') << c.catnum;
        if (occurrence > 1) {
            name << static_cast<char>('a' + occurrence - 1);
        }
        c.name = name.str();
        cases.push_back(std::move(c));
        pending1.clear();
    }
    return cases;
}

/// Times at which the reference driver evaluates (TestSGP4.cpp.reference): first t = 0
/// (printed straight after initialisation), then from start to stop in steps of `step`,
/// clamping the last step to `stop`.
std::vector<double> driver_times(const VerificationCase& c) {
    std::vector<double> times{0.0};
    double tsince = c.start_min;
    if (std::fabs(tsince) > 1.0e-8) {
        tsince -= c.step_min;
    }
    while (tsince < c.stop_min) {
        tsince += c.step_min;
        if (tsince > c.stop_min) {
            tsince = c.stop_min;
        }
        times.push_back(tsince);
    }
    return times;
}

std::vector<double> numbers_in(const std::string& line) {
    std::istringstream s(line);
    s.imbue(std::locale::classic());
    std::vector<double> out;
    double x = 0.0;
    while (s >> x) {
        out.push_back(x);
    }
    return out;
}

/// Rows of an STK .e ephemeris (time in seconds since epoch, km, km/s).
std::vector<RefRow> load_e_file(std::uint32_t catnum) {
    std::ostringstream fname;
    fname << std::setw(5) << std::setfill('0') << catnum << ".e";
    const fs::path path = kDataDir / "e" / fname.str();
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("cannot open " + path.string());
    }
    std::vector<RefRow> rows;
    bool in_data = false;
    std::string line;
    while (std::getline(in, line)) {
        line = strip_cr(line);
        if (line.find("EphemerisTimePosVel") != std::string::npos) {
            in_data = true;
            continue;
        }
        if (line.find("END Ephemeris") != std::string::npos) {
            break;
        }
        if (!in_data) {
            continue;
        }
        const auto n = numbers_in(line);
        if (n.size() == 7) {
            rows.push_back({n[0] / 60.0, {n[1], n[2], n[3]}, {n[4], n[5], n[6]}});
        }
    }
    return rows;
}

/// tcppver.out: blocks headed "<satnum> xx", rows start with t [min], r [km], v [km/s].
std::vector<std::vector<RefRow>> load_tcppver() {
    std::ifstream in(kDataDir / "tcppver.out");
    if (!in) {
        throw std::runtime_error("cannot open tcppver.out");
    }
    std::vector<std::vector<RefRow>> blocks;
    std::string line;
    while (std::getline(in, line)) {
        line = strip_cr(line);
        if (line.find("xx") != std::string::npos) {
            blocks.emplace_back();
            continue;
        }
        const auto n = numbers_in(line);
        if (n.size() >= 7 && !blocks.empty()) {
            blocks.back().push_back({n[0], {n[1], n[2], n[3]}, {n[4], n[5], n[6]}});
        }
    }
    return blocks;
}

const std::vector<VerificationCase>& all_cases() {
    static const std::vector<VerificationCase> cases = load_cases();
    return cases;
}

const std::vector<RefRow>& tcppver_block(const VerificationCase& c) {
    static const auto blocks = load_tcppver();
    return blocks.at(static_cast<std::size_t>(c.index));
}

/// The .e files are named by satellite number, so a repeated satellite's file holds only
/// its last run.
bool has_e_file(const VerificationCase& c) {
    const auto& cases = all_cases();
    return std::none_of(cases.begin() + c.index + 1, cases.end(),
                        [&](const VerificationCase& other) { return other.catnum == c.catnum; });
}

MeanElements parse_case(const VerificationCase& c) {
    TleParseOptions options;
    options.verify_checksum = !is_hand_edited_error_case(c.catnum);
    return parse_tle(c.line1, c.line2.substr(0, 69), options);
}

double max_component_diff(const Vec3& a, const Vec3& b) {
    return std::max({std::fabs(a.x - b.x), std::fabs(a.y - b.y), std::fabs(a.z - b.z)});
}

struct Comparison {
    std::size_t rows{0};
    double max_dr_km{0.0};      // largest component difference, rows within the default arc
    double max_dv_km_s{0.0};    // largest component difference, all rows
    double max_dr_long_km{0.0}; // largest component difference, long-arc rows
    double max_dt_min{0.0};
};

Comparison compare(const std::vector<double>& times, const std::vector<Sgp4Sample>& ours,
                   const std::vector<RefRow>& ref) {
    Comparison c;
    for (std::size_t k = 0; k < ref.size() && k < ours.size() && ours[k].ok(); ++k) {
        c.max_dt_min = std::max(c.max_dt_min, std::fabs(times[k] - ref[k].t_min));
        const double dr = max_component_diff(ours[k].state.position_km, ref[k].r);
        if (std::fabs(times[k]) > kLongArcThresholdMin) {
            c.max_dr_long_km = std::max(c.max_dr_long_km, dr);
        } else {
            c.max_dr_km = std::max(c.max_dr_km, dr);
        }
        c.max_dv_km_s =
            std::max(c.max_dv_km_s, max_component_diff(ours[k].state.velocity_km_s, ref[k].v));
        ++c.rows;
    }
    return c;
}

std::size_t leading_ok(const std::vector<Sgp4Sample>& samples) {
    std::size_t n = 0;
    while (n < samples.size() && samples[n].ok()) {
        ++n;
    }
    return n;
}

/// Propagates one case against one oracle, asserting row count, time grid and tolerances.
/// Returns the comparison for reporting.
Comparison check_against(const VerificationCase& c, Sgp4Mode mode,
                         const std::vector<RefRow>& ref, double time_tol_min,
                         const char* oracle) {
    const Sgp4Propagator prop(parse_case(c), {Sgp4Gravity::wgs72, mode});
    const std::vector<double> times = driver_times(c);
    const std::vector<Sgp4Sample> ours = prop.propagate(times);
    const std::size_t n_ok = leading_ok(ours);

    // Same number of rows means our propagation fails at exactly the reference's step.
    EXPECT_EQ(n_ok, ref.size()) << c.name << " vs " << oracle;
    const Comparison cmp = compare(times, ours, ref);
    EXPECT_LE(cmp.max_dt_min, time_tol_min) << c.name << " vs " << oracle;
    EXPECT_LE(cmp.max_dr_km, kPositionPrintTolKm) << c.name << " vs " << oracle;
    EXPECT_LE(cmp.max_dr_long_km, kLongArcPositionTolKm) << c.name << " vs " << oracle;
    EXPECT_LE(cmp.max_dv_km_s, kVelocityPrintTolKmS) << c.name << " vs " << oracle;
    return cmp;
}

class Sgp4Verification : public ::testing::TestWithParam<VerificationCase> {};

// Takes string_view by value: a const std::string& parameter bound to a temporary makes
// GCC 13 flag the returned reference (into a static vector) as possibly dangling.
const VerificationCase& find_case(std::string_view name) {
    for (const auto& c : all_cases()) {
        if (c.name == name) {
            return c;
        }
    }
    throw std::runtime_error("no verification case " + std::string(name));
}

} // namespace

TEST(Sgp4VerificationData, ChecksumsValidExceptHandEditedCases) {
    ASSERT_EQ(all_cases().size(), 33u);
    for (const auto& c : all_cases()) {
        const bool valid = tle_checksum(c.line1) == c.line1[68] - '0' &&
                           tle_checksum(c.line2) == c.line2[68] - '0';
        EXPECT_EQ(valid, !is_hand_edited_error_case(c.catnum)) << c.name;
    }
}

// 33334 was meant to trigger error code 2 (per its comment) but SGP4 rejects it at epoch with
// error 3 (lunisolar-perturbed eccentricity outside [0, 1]). The reference driver prints a
// t = 0 row regardless, and sgp4() returns *before* writing r and v on error 3, so the row
// holds whatever the driver's buffers last contained. This test proves that row is the
// previous case's (33333's) final printed state, i.e. an artifact, and that AstroVision
// correctly refuses the element set.
TEST(Sgp4VerificationData, EpochFailureCaseIsRejectedAndReferenceRowIsStale) {
    const VerificationCase& c = find_case("33334");
    try {
        const Sgp4Propagator prop(parse_case(c));
        FAIL() << "33334 should be rejected at epoch";
    } catch (const InvalidElementsError& e) {
        EXPECT_NE(std::string(e.what()).find("perturbed eccentricity"), std::string::npos)
            << e.what();
    }

    const VerificationCase& previous = find_case("33333");
    const auto last_of_previous = load_e_file(previous.catnum).back();
    for (const auto& rows : {load_e_file(c.catnum), tcppver_block(c)}) {
        ASSERT_EQ(rows.size(), 1u);
        EXPECT_EQ(rows[0].r, last_of_previous.r);
        EXPECT_EQ(rows[0].v, last_of_previous.v);
    }
}

// The only case where the two operation modes differ within the verification spans is
// 23599 (inclination 6.9 deg, deep space). The Lyddane-modified node from atan2 turns
// negative after ~280.5 min; AFSPC mode adds 2*pi to it, which also enters the longitude
// x_ls = M + omega + cos(i)*Omega, producing a discrete km-level jump. Improved mode does not.
TEST(Sgp4VerificationData, OperationModesDifferOnlyThroughTheLyddaneNodeWrap) {
    const MeanElements el = parse_case(find_case("23599"));
    const Sgp4Propagator afspc(el, {Sgp4Gravity::wgs72, Sgp4Mode::afspc});
    const Sgp4Propagator improved(el, {Sgp4Gravity::wgs72, Sgp4Mode::improved});
    for (double t = 0.0; t <= 280.0; t += 20.0) {
        EXPECT_EQ(afspc.propagate(t).state.position_km, improved.propagate(t).state.position_km)
            << "t=" << t;
    }
    double max_jump = 0.0;
    for (double t = 300.0; t <= 720.0; t += 20.0) {
        max_jump = std::max(max_jump, norm(afspc.propagate(t).state.position_km -
                                           improved.propagate(t).state.position_km));
    }
    EXPECT_GT(max_jump, 0.5);
    EXPECT_LT(max_jump, 2.0);
}

TEST_P(Sgp4Verification, ParserMatchesTwoline2rvBitForBit) {
    const VerificationCase& c = GetParam();
    const Sgp4InitInputs ours = to_sgp4_init_inputs(parse_case(c));

    // twoline2rv edits its input buffers in place, so give it NUL-terminated copies.
    std::array<char, 130> l1{};
    std::array<char, 130> l2{};
    ASSERT_LT(c.line1.size(), l1.size());
    ASSERT_LT(c.line2.size(), l2.size());
    std::copy(c.line1.begin(), c.line1.end(), l1.begin());
    std::copy(c.line2.begin(), c.line2.end(), l2.begin());
    double start = 0.0;
    double stop = 0.0;
    double step = 0.0;
    elsetrec ref{};
    SGP4Funcs::twoline2rv(l1.data(), l2.data(), 'v', 'e', 'a', wgs72, start, stop, step, ref);

    EXPECT_EQ(ours.inclo, ref.inclo);
    EXPECT_EQ(ours.nodeo, ref.nodeo);
    EXPECT_EQ(ours.ecco, ref.ecco);
    EXPECT_EQ(ours.argpo, ref.argpo);
    EXPECT_EQ(ours.mo, ref.mo);
    EXPECT_EQ(ours.no_kozai, ref.no_kozai);
    EXPECT_EQ(ours.bstar, ref.bstar);
    EXPECT_EQ(ours.ndot, ref.ndot);
    EXPECT_EQ(ours.nddot, ref.nddot);
    EXPECT_EQ(start, c.start_min);
    EXPECT_EQ(stop, c.stop_min);
    EXPECT_EQ(step, c.step_min);

    // Epoch: twoline2rv goes day-of-year → (h, m, s) → JD in floating point, while we add the
    // day fraction directly, so equality is not expected. Agreement within 1 µs.
    const double ref_epoch = (ref.jdsatepoch + ref.jdsatepochF) - 2433281.5;
    EXPECT_LT(std::fabs(ours.epoch_days_since_1950 - ref_epoch) * 86400.0, 1e-6) << c.name;
}

TEST_P(Sgp4Verification, MatchesOfficialEphemerisInAfspcMode) {
    const VerificationCase& c = GetParam();
    if (c.catnum == kEpochFailureCase) {
        GTEST_SKIP() << "rejected at epoch; see EpochFailureCaseIsRejectedAndReferenceRowIsStale";
    }
    if (!has_e_file(c)) {
        GTEST_SKIP() << ".e file holds a later run of the same satellite; checked vs tcppver.out";
    }
    // .e files print time in seconds with 6 decimals.
    const Comparison cmp =
        check_against(c, Sgp4Mode::afspc, load_e_file(c.catnum), 0.5e-6 / 60.0, ".e");
    std::cout << std::scientific << std::setprecision(2) << "[sgp4-ver .e afspc] " << std::left
              << std::setw(7) << c.name << " rows=" << std::setw(3) << cmp.rows
              << " max|dr_i|=" << cmp.max_dr_km << " km max|dv_i|=" << cmp.max_dv_km_s
              << " km/s";
    if (cmp.max_dr_long_km > 0.0) {
        std::cout << " long-arc max|dr_i|=" << cmp.max_dr_long_km << " km";
    }
    std::cout << '\n';
}

TEST_P(Sgp4Verification, MatchesTcppverInImprovedMode) {
    const VerificationCase& c = GetParam();
    if (c.catnum == kEpochFailureCase) {
        GTEST_SKIP() << "rejected at epoch; see EpochFailureCaseIsRejectedAndReferenceRowIsStale";
    }
    // tcppver.out prints time in minutes with 8 decimals.
    const Comparison cmp =
        check_against(c, Sgp4Mode::improved, tcppver_block(c), 0.5e-8, "tcppver.out");
    std::cout << std::scientific << std::setprecision(2) << "[sgp4-ver tcppver improved] "
              << std::left << std::setw(7) << c.name << " rows=" << std::setw(3) << cmp.rows
              << " max|dr_i|=" << cmp.max_dr_km << " km max|dv_i|=" << cmp.max_dv_km_s
              << " km/s";
    if (cmp.max_dr_long_km > 0.0) {
        std::cout << " long-arc max|dr_i|=" << cmp.max_dr_long_km << " km";
    }
    std::cout << '\n';
}

TEST_P(Sgp4Verification, BatchEqualsIndividualCalls) {
    const VerificationCase& c = GetParam();
    if (c.catnum == kEpochFailureCase) {
        EXPECT_THROW(Sgp4Propagator{parse_case(c)}, InvalidElementsError);
        return;
    }
    const Sgp4Propagator prop(parse_case(c));
    const std::vector<double> times = driver_times(c);
    const std::vector<Sgp4Sample> batch = prop.propagate(times);
    for (std::size_t k = 0; k < times.size(); ++k) {
        const Sgp4Sample single = prop.propagate(times[k]);
        ASSERT_EQ(single.status, batch[k].status) << c.name << " t=" << times[k];
        if (single.ok()) {
            EXPECT_EQ(single.state.position_km, batch[k].state.position_km)
                << c.name << " t=" << times[k];
            EXPECT_EQ(single.state.velocity_km_s, batch[k].state.velocity_km_s)
                << c.name << " t=" << times[k];
        }
    }
}

// The reference driver stops at the first error. Checked propagation must report a failure
// at every later driver time, even where raw SGP4 would say ok again.
TEST_P(Sgp4Verification, CheckedPropagationHonoursTheStopRule) {
    const VerificationCase& c = GetParam();
    if (c.catnum == kEpochFailureCase) {
        GTEST_SKIP() << "rejected at epoch";
    }
    const Sgp4Propagator prop(parse_case(c));
    const std::vector<double> times = driver_times(c);
    const std::vector<Sgp4Sample> raw = prop.propagate(times);
    const std::size_t n_ok = leading_ok(raw);
    for (std::size_t k = n_ok; k < times.size(); ++k) {
        EXPECT_FALSE(prop.propagate_checked(times[k]).ok()) << c.name << " t=" << times[k];
    }
    if (c.name == "20413b") {
        // The driver jumps from t = 0 straight to 1.844e6 min. Raw SGP4 itself reports decay
        // at 1.506e6 min (2.86 yr: lunisolar perturbations lower the perigee of this
        // e = 0.79 orbit below the surface), so every sampled time after t = 0 is post-decay.
        // Show that the failure is SGP4's own, not an artifact of the scan: raw SGP4 reports
        // decay at this perigee passage (found with a period/64 scan), and only for minutes,
        // which is why the guard tests the mean perigee rather than sampled radii.
        EXPECT_EQ(prop.propagate(1505861.451880965).status, Sgp4Status::decayed);
        EXPECT_TRUE(prop.propagate(1505861.451880965 + 30.0).ok());
        EXPECT_TRUE(prop.propagate_checked(0.0).ok());
        for (std::size_t k = 1; k < times.size(); ++k) {
            EXPECT_EQ(prop.propagate_checked(times[k]).status, Sgp4Status::decayed);
        }
        return;
    }
    // Before the reference's stop, checked equals raw (no failure hidden between samples).
    for (std::size_t k = 0; k < n_ok; ++k) {
        const Sgp4Sample checked = prop.propagate_checked(times[k]);
        ASSERT_TRUE(checked.ok()) << c.name << " t=" << times[k];
        EXPECT_EQ(checked.state.position_km, raw[k].state.position_km) << c.name;
    }
}

INSTANTIATE_TEST_SUITE_P(Vallado2006, Sgp4Verification, ::testing::ValuesIn(all_cases()),
                         // Not named `info`: that would shadow a name inside the gtest macro.
                         [](const ::testing::TestParamInfo<VerificationCase>& param_info) {
                             return "sat_" + param_info.param.name;
                         });
