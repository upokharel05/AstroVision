/// @file module.cpp
/// pybind11 bindings for astrovision_core. This layer converts types and maps exceptions.
/// It must not contain orbital mathematics.
///
/// Times cross the boundary as int64 nanoseconds since the Unix epoch (UTC). We deliberately
/// avoid pybind11/chrono.h, which interprets naive `datetime` objects as *local* time. The
/// Python wrapper in astrovision_engine/__init__.py enforces timezone-aware datetimes.
///
/// Vectors cross as (x, y, z) tuples of float; frames are part of the function names, so a
/// TEME vector cannot be passed where an ITRF vector is expected without it being visible.

#include <astrovision/batch.hpp>
#include <astrovision/elements.hpp>
#include <astrovision/error.hpp>
#include <astrovision/frames.hpp>
#include <astrovision/geodesy.hpp>
#include <astrovision/omm.hpp>
#include <astrovision/passes.hpp>
#include <astrovision/sgp4.hpp>
#include <astrovision/sun.hpp>
#include <astrovision/time.hpp>
#include <astrovision/tle.hpp>
#include <astrovision/topocentric.hpp>
#include <astrovision/version.hpp>

#include <pybind11/numpy.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include <chrono>
#include <optional>
#include <tuple>
#include <cstdint>
#include <iomanip>
#include <sstream>

namespace py = pybind11;
namespace av = astrovision;

namespace {

av::UtcTime from_unix_ns(std::int64_t ns) {
    return av::UtcTime{std::chrono::nanoseconds{ns}};
}

std::int64_t to_unix_ns(av::UtcTime t) { return t.time_since_epoch().count(); }

// std::tuple (not std::array) so results are Python tuples and stubs read
// tuple[float, float, float]; any length-3 sequence is accepted as input.
using Triple = std::tuple<double, double, double>;

Triple to_triple(const av::Vec3& v) { return {v.x, v.y, v.z}; }
av::Vec3 to_vec3(const Triple& t) { return {std::get<0>(t), std::get<1>(t), std::get<2>(t)}; }

using StatePair = std::pair<Triple, Triple>; // (position_km, velocity_km_s)

/// Batch results as NumPy arrays (one row per satellite, batch order).
struct NumpyBatchPositions {
    py::array_t<std::uint8_t> status;      // Sgp4Status codes; 0 = ok
    py::array_t<double> position_itrf_km;  // (N, 3)
    py::array_t<double> velocity_itrf_km_s; // (N, 3)
    py::array_t<double> latitude_rad;      // (N,)
    py::array_t<double> longitude_rad;     // (N,)
    py::array_t<double> height_km;         // (N,)
};

/// Batch look angles from one observer as NumPy arrays (batch order).
struct NumpyBatchSky {
    py::array_t<std::uint8_t> status;
    py::array_t<double> azimuth_rad;
    py::array_t<double> elevation_rad;
    py::array_t<double> range_km;
    py::array_t<double> range_rate_km_s;
    py::array_t<bool> sunlit;
};

NumpyBatchPositions to_numpy(const av::BatchPositions& b) {
    const auto n = static_cast<py::ssize_t>(b.status.size());
    NumpyBatchPositions out{
        py::array_t<std::uint8_t>(n),
        py::array_t<double>({n, py::ssize_t{3}}),
        py::array_t<double>({n, py::ssize_t{3}}),
        py::array_t<double>(n),
        py::array_t<double>(n),
        py::array_t<double>(n),
    };
    auto status = out.status.mutable_unchecked<1>();
    auto r = out.position_itrf_km.mutable_unchecked<2>();
    auto v = out.velocity_itrf_km_s.mutable_unchecked<2>();
    auto lat = out.latitude_rad.mutable_unchecked<1>();
    auto lon = out.longitude_rad.mutable_unchecked<1>();
    auto h = out.height_km.mutable_unchecked<1>();
    for (py::ssize_t i = 0; i < n; ++i) {
        const auto k = static_cast<std::size_t>(i);
        status(i) = static_cast<std::uint8_t>(b.status[k]);
        r(i, 0) = b.position_itrf_km[k].x;
        r(i, 1) = b.position_itrf_km[k].y;
        r(i, 2) = b.position_itrf_km[k].z;
        v(i, 0) = b.velocity_itrf_km_s[k].x;
        v(i, 1) = b.velocity_itrf_km_s[k].y;
        v(i, 2) = b.velocity_itrf_km_s[k].z;
        lat(i) = b.geodetic[k].latitude_rad;
        lon(i) = b.geodetic[k].longitude_rad;
        h(i) = b.geodetic[k].height_km;
    }
    return out;
}

} // namespace

PYBIND11_MODULE(_core, m) {
    m.doc() = "AstroVision orbital engine (C++). Use the astrovision_engine package, not _core.";
    m.attr("__version__") = av::kVersion;

    // ---- Exceptions -------------------------------------------------------------------------
    // Translators registered later are tried first, so register the base class first.
    static py::exception<av::Error> base_error(m, "AstroVisionError", PyExc_RuntimeError);
    // Input-validation errors subclass both AstroVisionError and the built-in ValueError.
    const auto value_error_bases = py::make_tuple(base_error, py::handle(PyExc_ValueError));
    static py::exception<av::InvalidArgumentError> invalid_argument(m, "InvalidArgumentError",
                                                                    value_error_bases);
    static py::exception<av::ParseError> parse_error(m, "ParseError", value_error_bases);
    static py::exception<av::InvalidElementsError> invalid_elements(m, "InvalidElementsError",
                                                                    value_error_bases);
    py::register_exception_translator([](std::exception_ptr p) {
        try {
            if (p) {
                std::rethrow_exception(p);
            }
        } catch (const av::InvalidArgumentError& e) {
            py::set_error(invalid_argument, e.what());
        } catch (const av::ParseError& e) {
            py::set_error(parse_error, e.what());
        } catch (const av::InvalidElementsError& e) {
            py::set_error(invalid_elements, e.what());
        } catch (const av::Error& e) {
            py::set_error(base_error, e.what());
        }
    });

    // ---- Time -------------------------------------------------------------------------------
    py::class_<av::JulianDate>(m, "JulianDate",
                               "Two-part Julian date: `whole` (JD at 0h, ends in .5) + "
                               "`fraction` of day in [0, 1).")
        .def(py::init<double, double>(), py::arg("whole"), py::arg("fraction"))
        .def_readonly("whole", &av::JulianDate::whole)
        .def_readonly("fraction", &av::JulianDate::fraction)
        .def_property_readonly("value", &av::JulianDate::value,
                               "Single-double JD (only ~40 µs resolution).")
        .def("days_since", &av::JulianDate::days_since, py::arg("earlier"),
             "Days elapsed since `earlier`, computed part by part to keep precision.")
        // __eq__ accepts any object (Liskov-compatible with object.__eq__); JulianDate is
        // immutable from Python, so it is also hashable.
        .def("__eq__",
             [](const av::JulianDate& self, const py::object& other) -> py::object {
                 if (!py::isinstance<av::JulianDate>(other)) {
                     return py::reinterpret_borrow<py::object>(Py_NotImplemented);
                 }
                 return py::bool_(self == other.cast<const av::JulianDate&>());
             })
        .def("__hash__",
             [](const av::JulianDate& self) {
                 return py::hash(py::make_tuple(self.whole, self.fraction));
             })
        .def("__repr__", [](const av::JulianDate& jd) {
            std::ostringstream os;
            os << std::setprecision(17) << "JulianDate(whole=" << jd.whole
               << ", fraction=" << jd.fraction << ")";
            return os.str();
        });

    m.def(
        "julian_date_from_unix_ns",
        [](std::int64_t ns) { return av::to_julian_date(from_unix_ns(ns)); }, py::arg("unix_ns"),
        "Julian date (UTC) from integer nanoseconds since 1970-01-01T00:00:00Z.");

    m.def(
        "julian_date_from_calendar",
        [](int y, int mo, int d, int h, int mi, double s) {
            return av::to_julian_date(y, mo, d, h, mi, s);
        },
        py::arg("year"), py::arg("month"), py::arg("day"), py::arg("hour") = 0,
        py::arg("minute") = 0, py::arg("second") = 0.0,
        "Julian date from UTC calendar components. Raises InvalidArgumentError if invalid.");

    m.def(
        "julian_date_to_unix_ns", [](const av::JulianDate& jd) { return to_unix_ns(av::to_utc(jd)); },
        py::arg("jd"), "Nanoseconds since the Unix epoch (UTC) for a Julian date.");

    m.def("julian_centuries_since_j2000", &av::julian_centuries_since_j2000, py::arg("jd"),
          "Julian centuries since J2000.0 (JD 2451545.0).");

    m.def("gmst_iau82", &av::gmst_iau82, py::arg("jd_ut1"),
          "Greenwich Mean Sidereal Time (IAU-82) in radians, in [0, 2*pi).");

    // ---- Elements ---------------------------------------------------------------------------
    py::class_<av::MeanElements>(m, "MeanElements",
                                 "GP mean elements (SGP4/WGS-72), in published units.")
        .def_readonly("catalog_number", &av::MeanElements::catalog_number)
        .def_readonly("international_designator", &av::MeanElements::international_designator)
        .def_readonly("classification", &av::MeanElements::classification)
        .def_readonly("epoch", &av::MeanElements::epoch, "Element epoch (UTC).")
        .def_readonly("mean_motion_rev_per_day", &av::MeanElements::mean_motion_rev_per_day)
        .def_readonly("eccentricity", &av::MeanElements::eccentricity)
        .def_readonly("inclination_deg", &av::MeanElements::inclination_deg)
        .def_readonly("raan_deg", &av::MeanElements::raan_deg)
        .def_readonly("arg_perigee_deg", &av::MeanElements::arg_perigee_deg)
        .def_readonly("mean_anomaly_deg", &av::MeanElements::mean_anomaly_deg)
        .def_readonly("bstar", &av::MeanElements::bstar)
        .def_readonly("mean_motion_dot", &av::MeanElements::mean_motion_dot)
        .def_readonly("mean_motion_ddot", &av::MeanElements::mean_motion_ddot)
        .def_readonly("ephemeris_type", &av::MeanElements::ephemeris_type)
        .def_readonly("element_set_number", &av::MeanElements::element_set_number)
        .def_readonly("revolution_number", &av::MeanElements::revolution_number);

    m.def(
        "parse_tle",
        [](const std::string& line1, const std::string& line2, bool verify_checksum) {
            av::TleParseOptions options;
            options.verify_checksum = verify_checksum;
            return av::parse_tle(line1, line2, options);
        },
        py::arg("line1"), py::arg("line2"), py::arg("verify_checksum") = true,
        "Parses a two-line element set. Raises ParseError or InvalidElementsError.");

    m.def(
        "parse_omm", [](const av::OmmFields& fields) { return av::parse_omm(fields); },
        py::arg("fields"),
        "Mean elements from one OMM record given as {CCSDS keyword: value text}.\n\n"
        "Pass the original decimal text, e.g. from\n"
        "json.loads(..., parse_float=str, parse_int=str).\n"
        "Raises ParseError or InvalidElementsError.");

    m.def(
        "parse_ccsds_epoch", [](const std::string& text) { return av::parse_ccsds_epoch(text); },
        py::arg("text"), "CCSDS UTC epoch (calendar or ordinal form) -> JulianDate.");

    m.def(
        "normalize_international_designator",
        [](const std::string& text) { return av::normalize_international_designator(text); },
        py::arg("text"), "Canonical COSPAR designator 'YYYY-NNNP[PP]' from TLE or OMM form.");

    // ---- SGP4 -------------------------------------------------------------------------------
    py::enum_<av::Sgp4Gravity>(m, "Sgp4Gravity")
        .value("WGS72", av::Sgp4Gravity::wgs72)
        .value("WGS72_OLD", av::Sgp4Gravity::wgs72_old)
        .value("WGS84", av::Sgp4Gravity::wgs84);
    py::enum_<av::Sgp4Mode>(m, "Sgp4Mode")
        .value("AFSPC", av::Sgp4Mode::afspc)
        .value("IMPROVED", av::Sgp4Mode::improved);
    py::enum_<av::Sgp4Status>(m, "Sgp4Status")
        .value("OK", av::Sgp4Status::ok)
        .value("MEAN_ECCENTRICITY_OUT_OF_RANGE", av::Sgp4Status::mean_eccentricity_out_of_range)
        .value("MEAN_MOTION_NON_POSITIVE", av::Sgp4Status::mean_motion_non_positive)
        .value("PERTURBED_ECCENTRICITY_OUT_OF_RANGE",
               av::Sgp4Status::perturbed_eccentricity_out_of_range)
        .value("SEMI_LATUS_RECTUM_NEGATIVE", av::Sgp4Status::semi_latus_rectum_negative)
        .value("DECAYED", av::Sgp4Status::decayed);

    py::class_<av::Sgp4Sample>(m, "Sgp4Sample",
                               "One SGP4 result. TEME position/velocity are NaN unless ok.")
        .def_readonly("status", &av::Sgp4Sample::status)
        .def_property_readonly("ok", &av::Sgp4Sample::ok)
        .def_property_readonly("position_teme_km",
                               [](const av::Sgp4Sample& s) { return to_triple(s.state.position_km); })
        .def_property_readonly(
            "velocity_teme_km_s",
            [](const av::Sgp4Sample& s) { return to_triple(s.state.velocity_km_s); });

    py::class_<av::MeanOrbit>(m, "MeanOrbit",
                              "Mean-orbit quantities as SGP4 derives them (WGS-72).\n\n"
                              "Altitudes are above the WGS-72 equatorial radius,\n"
                              "not geodetic heights.")
        .def_readonly("mean_motion_brouwer_rad_min", &av::MeanOrbit::mean_motion_brouwer_rad_min)
        .def_readonly("period_min", &av::MeanOrbit::period_min)
        .def_readonly("semi_major_axis_km", &av::MeanOrbit::semi_major_axis_km)
        .def_readonly("perigee_altitude_km", &av::MeanOrbit::perigee_altitude_km)
        .def_readonly("apogee_altitude_km", &av::MeanOrbit::apogee_altitude_km)
        .def_readonly("deep_space", &av::MeanOrbit::deep_space);

    py::class_<av::Sgp4Propagator>(m, "Sgp4Propagator",
                                   "SGP4 propagator for one element set (immutable, thread-safe).")
        .def(py::init([](const av::MeanElements& el, av::Sgp4Gravity g, av::Sgp4Mode mode) {
                 return av::Sgp4Propagator(el, av::Sgp4Options{g, mode});
             }),
             py::arg("elements"), py::arg_v("gravity", av::Sgp4Gravity::wgs72, "Sgp4Gravity.WGS72"),
             py::arg_v("mode", av::Sgp4Mode::afspc, "Sgp4Mode.AFSPC"))
        .def_property_readonly("elements", &av::Sgp4Propagator::elements)
        .def_property_readonly("mean_orbit", &av::Sgp4Propagator::mean_orbit)
        .def(
            "propagate_minutes",
            [](const av::Sgp4Propagator& p, double minutes) { return p.propagate(minutes); },
            py::arg("minutes_since_epoch"))
        .def(
            "propagate_unix_ns",
            [](const av::Sgp4Propagator& p, std::int64_t ns) {
                return p.propagate(from_unix_ns(ns));
            },
            py::arg("unix_ns"))
        .def(
            "propagate_checked_minutes",
            [](const av::Sgp4Propagator& p, double minutes) {
                return p.propagate_checked(minutes);
            },
            py::arg("minutes_since_epoch"),
            "Like propagate_minutes, but an SGP4 failure is permanent: once SGP4 has failed\n"
            "between the epoch and t, t reports that failure (see sgp4.hpp).")
        .def(
            "propagate_checked_unix_ns",
            [](const av::Sgp4Propagator& p, std::int64_t ns) {
                return p.propagate_checked(from_unix_ns(ns));
            },
            py::arg("unix_ns"))
        .def(
            "minutes_since_epoch_unix_ns",
            [](const av::Sgp4Propagator& p, std::int64_t ns) {
                return p.minutes_since_epoch(from_unix_ns(ns));
            },
            py::arg("unix_ns"));

    // ---- Frames -----------------------------------------------------------------------------
    py::enum_<av::TemeEquinox>(m, "TemeEquinox")
        .value("GMST82_KINEMATIC", av::TemeEquinox::gmst82_kinematic)
        .value("GMST82", av::TemeEquinox::gmst82);

    py::class_<av::EarthOrientation>(m, "EarthOrientation",
                                     "IERS Earth orientation parameters (SI units: s, rad).")
        .def(py::init([](double dut1, double xp, double yp, double lod) {
                 return av::EarthOrientation{dut1, xp, yp, lod};
             }),
             py::arg("ut1_minus_utc_s") = 0.0, py::arg("polar_motion_x_rad") = 0.0,
             py::arg("polar_motion_y_rad") = 0.0, py::arg("length_of_day_s") = 0.0)
        .def_readonly("ut1_minus_utc_s", &av::EarthOrientation::ut1_minus_utc_s)
        .def_readonly("polar_motion_x_rad", &av::EarthOrientation::polar_motion_x_rad)
        .def_readonly("polar_motion_y_rad", &av::EarthOrientation::polar_motion_y_rad)
        .def_readonly("length_of_day_s", &av::EarthOrientation::length_of_day_s);

    m.def(
        "teme_to_itrf_unix_ns",
        [](const Triple& r, const Triple& v, std::int64_t ns, const av::EarthOrientation& eop,
           av::TemeEquinox equinox) -> StatePair {
            const av::EcefState e = av::teme_to_ecef({to_vec3(r), to_vec3(v)}, from_unix_ns(ns),
                                                     av::FrameOptions{eop, equinox});
            return {to_triple(e.position_km), to_triple(e.velocity_km_s)};
        },
        py::arg("position_teme_km"), py::arg("velocity_teme_km_s"), py::arg("unix_ns"),
        py::arg_v("eop", av::EarthOrientation{}, "EarthOrientation()"),
        py::arg_v("equinox", av::TemeEquinox::gmst82_kinematic, "TemeEquinox.GMST82_KINEMATIC"),
        "TEME -> ITRF. Returns (position_itrf_km, velocity_itrf_km_s).");

    m.def(
        "itrf_to_teme_unix_ns",
        [](const Triple& r, const Triple& v, std::int64_t ns, const av::EarthOrientation& eop,
           av::TemeEquinox equinox) -> StatePair {
            const av::TemeState t = av::ecef_to_teme({to_vec3(r), to_vec3(v)}, from_unix_ns(ns),
                                                     av::FrameOptions{eop, equinox});
            return {to_triple(t.position_km), to_triple(t.velocity_km_s)};
        },
        py::arg("position_itrf_km"), py::arg("velocity_itrf_km_s"), py::arg("unix_ns"),
        py::arg_v("eop", av::EarthOrientation{}, "EarthOrientation()"),
        py::arg_v("equinox", av::TemeEquinox::gmst82_kinematic, "TemeEquinox.GMST82_KINEMATIC"),
        "ITRF -> TEME. Returns (position_teme_km, velocity_teme_km_s).");

    m.def(
        "teme_to_pef_angle",
        [](const av::JulianDate& jd_ut1, av::TemeEquinox eq) {
            return av::teme_to_pef_angle(jd_ut1, eq);
        },
        py::arg("jd_ut1"), py::arg_v("equinox", av::TemeEquinox::gmst82_kinematic, "TemeEquinox.GMST82_KINEMATIC"),
        "Angle theta of ROT3(theta) taking TEME to PEF [rad].");

    m.def("earth_rotation_rate", &av::earth_rotation_rate, py::arg("length_of_day_s") = 0.0,
          "Earth's inertial rotation rate including the LOD correction [rad/s].");

    // ---- Geodesy ----------------------------------------------------------------------------
    py::class_<av::Geodetic>(m, "Geodetic", "WGS-84 geodetic coordinates (radians, km).")
        .def(py::init([](double lat, double lon, double h) {
                 av::Geodetic g{lat, lon, h};
                 (void)av::geodetic_to_ecef(g); // validates
                 return g;
             }),
             py::arg("latitude_rad"), py::arg("longitude_rad"), py::arg("height_km") = 0.0)
        .def_static("from_degrees", &av::Geodetic::from_degrees, py::arg("latitude_deg"),
                    py::arg("longitude_deg"), py::arg("height_km") = 0.0)
        .def_readonly("latitude_rad", &av::Geodetic::latitude_rad)
        .def_readonly("longitude_rad", &av::Geodetic::longitude_rad)
        .def_readonly("height_km", &av::Geodetic::height_km)
        .def("__repr__", [](const av::Geodetic& g) {
            std::ostringstream os;
            os << std::setprecision(12) << "Geodetic(latitude_rad=" << g.latitude_rad
               << ", longitude_rad=" << g.longitude_rad << ", height_km=" << g.height_km << ")";
            return os.str();
        });

    m.def(
        "geodetic_to_itrf",
        [](const av::Geodetic& g) { return to_triple(av::geodetic_to_ecef(g)); }, py::arg("site"),
        "WGS-84 geodetic -> ITRF position [km].");
    m.def(
        "itrf_to_geodetic", [](const Triple& r) { return av::ecef_to_geodetic(to_vec3(r)); },
        py::arg("position_itrf_km"), "ITRF position [km] -> WGS-84 geodetic (exact inverse).");

    // ---- Topocentric ------------------------------------------------------------------------
    py::class_<av::Observer>(m, "Observer", "Ground observer on the WGS-84 ellipsoid.")
        .def(py::init<const av::Geodetic&>(), py::arg("site"))
        .def_property_readonly("site", &av::Observer::site)
        .def_property_readonly("position_itrf_km",
                               [](const av::Observer& o) { return to_triple(o.position_itrf_km()); });

    py::class_<av::LookAngles>(m, "LookAngles",
                               "Geometric look angles (no refraction). Azimuth from north via east.")
        .def_readonly("azimuth_rad", &av::LookAngles::azimuth_rad)
        .def_readonly("elevation_rad", &av::LookAngles::elevation_rad)
        .def_readonly("range_km", &av::LookAngles::range_km)
        .def_readonly("range_rate_km_s", &av::LookAngles::range_rate_km_s)
        .def_property_readonly("enu_km",
                               [](const av::LookAngles& la) { return to_triple(la.enu_km); });

    m.def(
        "look_angles",
        [](const av::Observer& o, const Triple& r, const Triple& v) {
            return av::look_angles(o, av::EcefState{to_vec3(r), to_vec3(v)});
        },
        py::arg("observer"), py::arg("position_itrf_km"), py::arg("velocity_itrf_km_s"),
        "Azimuth, elevation, range and range-rate of an ITRF state seen from `observer`.");

    // ---- Batch ------------------------------------------------------------------------------
    py::class_<NumpyBatchPositions>(m, "BatchPositions",
                                    "Earth-fixed states of a batch at one instant, as NumPy\n"
                                    "arrays in batch order. Rows whose status is not 0 (OK)\n"
                                    "are NaN.")
        .def_readonly("status", &NumpyBatchPositions::status)
        .def_readonly("position_itrf_km", &NumpyBatchPositions::position_itrf_km)
        .def_readonly("velocity_itrf_km_s", &NumpyBatchPositions::velocity_itrf_km_s)
        .def_readonly("latitude_rad", &NumpyBatchPositions::latitude_rad)
        .def_readonly("longitude_rad", &NumpyBatchPositions::longitude_rad)
        .def_readonly("height_km", &NumpyBatchPositions::height_km);

    py::class_<NumpyBatchSky>(m, "BatchSky",
                              "Look angles and illumination of a batch from one observer at one\n"
                              "instant (NumPy arrays, batch order). NaN where status is not 0.")
        .def_readonly("status", &NumpyBatchSky::status)
        .def_readonly("azimuth_rad", &NumpyBatchSky::azimuth_rad)
        .def_readonly("elevation_rad", &NumpyBatchSky::elevation_rad)
        .def_readonly("range_km", &NumpyBatchSky::range_km)
        .def_readonly("range_rate_km_s", &NumpyBatchSky::range_rate_km_s)
        .def_readonly("sunlit", &NumpyBatchSky::sunlit);

    py::class_<av::PropagatorBatch>(m, "PropagatorBatch",
                                    "Many satellites at one instant in a single engine call\n"
                                    "(checked SGP4 -> TEME -> ITRF -> geodetic).")
        .def(py::init<std::vector<av::Sgp4Propagator>>(), py::arg("propagators"))
        .def("__len__", &av::PropagatorBatch::size)
        .def(
            "positions_at_unix_ns",
            [](const av::PropagatorBatch& batch, std::int64_t ns, const av::EarthOrientation& eop,
               av::TemeEquinox equinox) {
                av::BatchPositions result;
                {
                    py::gil_scoped_release release; // pure C++: let other threads run
                    result = batch.positions_at(from_unix_ns(ns), av::FrameOptions{eop, equinox});
                }
                return to_numpy(result);
            },
            py::arg("unix_ns"), py::arg_v("eop", av::EarthOrientation{}, "EarthOrientation()"),
            py::arg_v("equinox", av::TemeEquinox::gmst82_kinematic,
                      "TemeEquinox.GMST82_KINEMATIC"))
        .def(
            "sky_at_unix_ns",
            [](const av::PropagatorBatch& batch, const av::Observer& observer, std::int64_t ns,
               const av::EarthOrientation& eop, av::TemeEquinox equinox) {
                av::BatchSky sky;
                {
                    py::gil_scoped_release release;
                    sky = batch.sky_at(observer, from_unix_ns(ns), av::FrameOptions{eop, equinox});
                }
                const auto n = static_cast<py::ssize_t>(sky.status.size());
                NumpyBatchSky out{py::array_t<std::uint8_t>(n), py::array_t<double>(n),
                                  py::array_t<double>(n), py::array_t<double>(n),
                                  py::array_t<double>(n), py::array_t<bool>(n)};
                auto st = out.status.mutable_unchecked<1>();
                auto az = out.azimuth_rad.mutable_unchecked<1>();
                auto el = out.elevation_rad.mutable_unchecked<1>();
                auto rg = out.range_km.mutable_unchecked<1>();
                auto rr = out.range_rate_km_s.mutable_unchecked<1>();
                auto lit = out.sunlit.mutable_unchecked<1>();
                for (py::ssize_t i = 0; i < n; ++i) {
                    const auto k = static_cast<std::size_t>(i);
                    st(i) = static_cast<std::uint8_t>(sky.status[k]);
                    az(i) = sky.azimuth_rad[k];
                    el(i) = sky.elevation_rad[k];
                    rg(i) = sky.range_km[k];
                    rr(i) = sky.range_rate_km_s[k];
                    lit(i) = sky.sunlit[k];
                }
                return out;
            },
            py::arg("observer"), py::arg("unix_ns"),
            py::arg_v("eop", av::EarthOrientation{}, "EarthOrientation()"),
            py::arg_v("equinox", av::TemeEquinox::gmst82_kinematic,
                      "TemeEquinox.GMST82_KINEMATIC"));

    // ---- Sun, illumination and passes -------------------------------------------------------
    m.def(
        "sun_position_mod_km",
        [](const av::JulianDate& jd_ut1) { return to_triple(av::sun_position_mod_km(jd_ut1)); },
        py::arg("jd_ut1"),
        "Geocentric Sun [km], mean equator and equinox of date (Vallado Alg. 29, ~0.01 deg).");
    m.def(
        "is_sunlit",
        [](const Triple& r_sat, const Triple& r_sun) {
            return av::is_sunlit(to_vec3(r_sat), to_vec3(r_sun));
        },
        py::arg("r_sat_km"), py::arg("r_sun_km"),
        "Sun-centre visible from the satellite (Earth as a sphere); vectors in one frame.");
    m.def(
        "sun_look_angles_unix_ns",
        [](const av::Observer& o, std::int64_t ns, const av::EarthOrientation& eop,
           av::TemeEquinox equinox) {
            return av::sun_look_angles(o, from_unix_ns(ns), av::FrameOptions{eop, equinox});
        },
        py::arg("observer"), py::arg("unix_ns"),
        py::arg_v("eop", av::EarthOrientation{}, "EarthOrientation()"),
        py::arg_v("equinox", av::TemeEquinox::gmst82_kinematic, "TemeEquinox.GMST82_KINEMATIC"));

    py::class_<av::PassPoint>(m, "PassPoint")
        .def_property_readonly("unix_ns", [](const av::PassPoint& p) { return to_unix_ns(p.time); })
        .def_readonly("azimuth_rad", &av::PassPoint::azimuth_rad)
        .def_readonly("elevation_rad", &av::PassPoint::elevation_rad)
        .def_readonly("range_km", &av::PassPoint::range_km);

    py::class_<av::Pass>(m, "Pass")
        .def_readonly("rise", &av::Pass::rise)
        .def_readonly("culmination", &av::Pass::culmination)
        .def_readonly("set", &av::Pass::set)
        .def_readonly("starts_before_window", &av::Pass::starts_before_window)
        .def_readonly("ends_after_window", &av::Pass::ends_after_window)
        .def_readonly("visible", &av::Pass::visible)
        .def_readonly("sunlit_at_culmination", &av::Pass::sunlit_at_culmination)
        .def_property_readonly("visible_from_unix_ns",
                               [](const av::Pass& p) -> std::optional<std::int64_t> {
                                   if (!p.visible_from) return std::nullopt;
                                   return to_unix_ns(*p.visible_from);
                               })
        .def_property_readonly("visible_until_unix_ns",
                               [](const av::Pass& p) -> std::optional<std::int64_t> {
                                   if (!p.visible_until) return std::nullopt;
                                   return to_unix_ns(*p.visible_until);
                               });

    py::class_<av::PassSearch>(m, "PassSearch")
        .def_readonly("passes", &av::PassSearch::passes)
        .def_readonly("status", &av::PassSearch::status)
        .def_readonly("step_s", &av::PassSearch::step_s)
        .def_property_readonly("stopped_at_unix_ns",
                               [](const av::PassSearch& s) -> std::optional<std::int64_t> {
                                   if (!s.stopped_at) return std::nullopt;
                                   return to_unix_ns(*s.stopped_at);
                               });

    m.def(
        "find_passes_unix_ns",
        [](const av::Sgp4Propagator& prop, const av::Observer& observer, std::int64_t start_ns,
           std::int64_t end_ns, double min_elevation_rad, double twilight_sun_elevation_rad,
           double visibility_step_s, const av::EarthOrientation& eop, av::TemeEquinox equinox) {
            av::PassOptions options;
            options.min_elevation_rad = min_elevation_rad;
            options.twilight_sun_elevation_rad = twilight_sun_elevation_rad;
            options.visibility_step_s = visibility_step_s;
            options.frame = av::FrameOptions{eop, equinox};
            py::gil_scoped_release release;
            return av::find_passes(prop, observer, from_unix_ns(start_ns), from_unix_ns(end_ns),
                                   options);
        },
        py::arg("propagator"), py::arg("observer"), py::arg("start_unix_ns"),
        py::arg("end_unix_ns"), py::arg("min_elevation_rad") = 0.0,
        py::arg("twilight_sun_elevation_rad") = -6.0 * 3.141592653589793 / 180.0,
        py::arg("visibility_step_s") = 10.0,
        py::arg_v("eop", av::EarthOrientation{}, "EarthOrientation()"),
        py::arg_v("equinox", av::TemeEquinox::gmst82_kinematic, "TemeEquinox.GMST82_KINEMATIC"),
        "Predict passes over [start, end] (see passes.hpp). Times as Unix ns.");
}
