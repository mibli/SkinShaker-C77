#pragma once

#include <RED4ext/RED4ext.hpp>
#include <RED4ext/ResourceLoader.hpp>

#include <cstdint>
#include <string>
#include <variant>

namespace IronFixer {

enum class ResourceFlightStatus : std::uint8_t {
    NotSubmitted,
    LoaderUnavailable,
    NoToken,
    Pending,
    Failed,
    Loaded
};
enum class ResourceReadError : std::uint8_t {
    LoaderUnavailable,
    NoToken,
    NotReady,
    LoadFailed,
    InvalidResource,
    WrongPath,
    WrongType
};

/**
 * [VerifiedEngineContext] Owns a single SDK resource request. No callbacks or dependent jobs.
 * Register in NativeFlightRegistry before Submit; retire only after IsFinished. The borrowed
 * resource from Read must never escape capture, and destruction must stay on the native context.
 */
class ResourceFlight {
  public:
    ResourceFlight() = default;
    ResourceFlight(const ResourceFlight&) = delete;
    ResourceFlight& operator=(const ResourceFlight&) = delete;

    /** Submit once using a path supplied by the caller, with default SDK request flags. */
    void Submit(const std::string& path) noexcept;

    /** Inspect SDK token state without fetching, waiting or registering callbacks. */
    [[nodiscard]] ResourceFlightStatus GetStatus() const noexcept;

    /** True when no token was returned or the SDK reports loaded/failed. */
    [[nodiscard]] bool IsFinished() const noexcept;

    /** Validate a successful resource's path and RTTI; return a borrowed pointer or typed error. */
    [[nodiscard]] std::variant<const RED4ext::CResource*, ResourceReadError>
    Read(const char* expectedClass) const;

  private:
    RED4ext::ResourcePath requestedPath;
    RED4ext::SharedPtr<RED4ext::ResourceToken<>> resourceToken;
    ResourceFlightStatus submission = ResourceFlightStatus::NotSubmitted;
};

} // namespace IronFixer
