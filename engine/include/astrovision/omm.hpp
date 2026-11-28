#pragma once
/// @file omm.hpp
/// CCSDS Orbit Mean-Elements Message (OMM, CCSDS 502.0-B) interpretation for SGP4 data.
///
/// OMM is distributed as JSON, XML, KVN and CSV, but every encoding carries the same CCSDS
/// keywords. The *container* (e.g. JSON) is decoded by the Python ingestion layer, which
/// passes each record here as a keyword → text map. Passing the original decimal text, not a
/// float, avoids any intermediate rounding. All numeric parsing, unit handling and validation
/// happens in this one place, whatever the source format.
///
/// Keywords (units as published for SGP4 data, identical to the TLE's):
///
///   required  NORAD_CAT_ID, EPOCH, MEAN_MOTION [rev/day], ECCENTRICITY, INCLINATION [deg],
///             RA_OF_ASC_NODE [deg], ARG_OF_PERICENTER [deg], MEAN_ANOMALY [deg], BSTAR [1/ER]
///   optional  MEAN_MOTION_DOT [rev/day², ṅ/2], MEAN_MOTION_DDOT [rev/day³, n̈/6],
///             EPHEMERIS_TYPE, CLASSIFICATION_TYPE, ELEMENT_SET_NO, REV_AT_EPOCH, OBJECT_ID
///   checked   CENTER_NAME = EARTH, REF_FRAME = TEME, TIME_SYSTEM = UTC,
///             MEAN_ELEMENT_THEORY = SGP4 or SGP/SGP4 (when present)
///
/// Other keywords (OBJECT_NAME, CCSDS_OMM_VERS, COMMENT, ORIGINATOR, ...) are metadata and
/// are ignored here.

#include <astrovision/elements.hpp>
#include <astrovision/time.hpp>

#include <functional>
#include <map>
#include <string>
#include <string_view>

namespace astrovision {

/// One OMM record: CCSDS keyword → value text.
using OmmFields = std::map<std::string, std::string, std::less<>>;

/// Builds validated mean elements from one OMM record.
/// @throws ParseError for missing keywords, malformed values, or a header that names a
///         different frame, centre, time system or theory (e.g. SGP4-XP).
/// @throws InvalidElementsError when values are outside SGP4's domain (see validate()).
[[nodiscard]] MeanElements parse_omm(const OmmFields& fields);

/// Parses a CCSDS UTC epoch, "YYYY-MM-DDThh:mm:ss[.fff…][Z]" or the ordinal form
/// "YYYY-DDDThh:mm:ss[.fff…][Z]", into a two-part Julian date.
/// @throws ParseError if malformed. Leap seconds (ss = 60) are rejected because UtcTime
///         cannot represent them; treating one as the next second would put LEO positions
///         ~7.7 km off.
[[nodiscard]] JulianDate parse_ccsds_epoch(std::string_view text);

} // namespace astrovision
