#pragma once

#include <cstdint>
#include <variant>

#include <RED4ext/RED4ext.hpp>

namespace IronFixer {

/** Identifies the failure of a record lookup, weak-handle lock or reflected getter. */
enum class RecordReadError : std::uint8_t {
    EngineUnavailable,
    RecordNotFound,
    WrongRecordType,
    ExpiredHandle,
    MissingMethod,
    InvocationFailed,
    UnexpectedSignature,
    WrongRecordID,
    LimitExceeded,
    Cancelled,
};

/** Identifies a failed read; recordID and getter are empty when not known or applicable. */
struct RecordReadFailure {
    RecordReadError error;
    RED4ext::TweakDBID recordID;
    RED4ext::CName getter;
};

/** Owns either the requested value or the reason the read failed. */
template <typename T> using RecordReadResult = std::variant<T, RecordReadFailure>;

} // namespace IronFixer
