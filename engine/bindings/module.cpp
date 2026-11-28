/// @file module.cpp
/// pybind11 bindings for astrovision_core. This layer converts types and maps exceptions.
/// It must not contain orbital mathematics.
///
/// Times cross the boundary as int64 nanoseconds since the Unix epoch (UTC). We deliberately
/// avoid pybind11/chrono.h, which interprets naive `datetime` objects as *local* time. The
/// Python wrapper in astrovision_engine/__init__.py enforces timezone-aware datetimes.

#include <astrovision/error.hpp>
#include <astrovision/time.hpp>
#include <astrovision/version.hpp>

#include <pybind11/pybind11.h>

#include <chrono>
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

} // namespace

PYBIND11_MODULE(_core, m) {
    m.doc() = "AstroVision orbital engine (C++). Use the astrovision_engine package, not _core.";
    m.attr("__version__") = av::kVersion;

    // ---- Exceptions -------------------------------------------------------------------------
    // Translators registered later are tried first, so register the base class first.
    static py::exception<av::Error> base_error(m, "AstroVisionError", PyExc_RuntimeError);
    // InvalidArgumentError subclasses both AstroVisionError and the built-in ValueError.
    static py::exception<av::InvalidArgumentError> invalid_argument(
        m, "InvalidArgumentError", py::make_tuple(base_error, py::handle(PyExc_ValueError)));
    py::register_exception_translator([](std::exception_ptr p) {
        try {
            if (p) {
                std::rethrow_exception(p);
            }
        } catch (const av::InvalidArgumentError& e) {
            py::set_error(invalid_argument, e.what());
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
}
