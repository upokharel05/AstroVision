#pragma once
/// @file error.hpp
/// Exception hierarchy for the engine. Exceptions signal invalid *inputs* (programming or data
/// errors). Physically meaningful propagation outcomes such as satellite decay are reported as
/// status values instead, never as exceptions.

#include <stdexcept>

namespace astrovision {

/// Base class for all engine exceptions.
class Error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

/// An argument lies outside its valid domain (e.g. month 13, NaN time).
class InvalidArgumentError : public Error {
public:
    using Error::Error;
};

/// Malformed input text (e.g. a TLE with a bad checksum or an unreadable field).
class ParseError : public Error {
public:
    using Error::Error;
};

/// Orbital elements are syntactically valid but physically or numerically unusable
/// (e.g. eccentricity >= 1), or SGP4 rejected them at epoch.
class InvalidElementsError : public Error {
public:
    using Error::Error;
};

} // namespace astrovision
