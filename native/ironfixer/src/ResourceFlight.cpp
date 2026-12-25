#include <ironfixer/ResourceFlight.hpp>

#include <RED4ext/RTTISystem.hpp>

#include <exception>

namespace IronFixer {

void ResourceFlight::Submit(RED4ext::ResourcePath path) noexcept
{
    if (submission != ResourceFlightStatus::NotSubmitted) {
        return;
    }

    requestedPath = path;
    RED4ext::ResourceLoader* loader = nullptr;

    try {
        loader = RED4ext::ResourceLoader::Get();
    } catch (...) {
        submission = ResourceFlightStatus::LoaderUnavailable;
        return;
    }

    if (!loader) {
        submission = ResourceFlightStatus::LoaderUnavailable;
        return;
    }

    try {
        resourceToken = loader->LoadAsync(requestedPath);
    } catch (...) {
        // An exception crossing the native submission boundary cannot prove that no job
        // was admitted. Do not invent a safe terminal result in that ambiguous state.
        std::terminate();
    }

    submission = resourceToken ? ResourceFlightStatus::Pending : ResourceFlightStatus::NoToken;
}

ResourceFlightStatus ResourceFlight::GetStatus() const noexcept
{
    if (!resourceToken) {
        return submission;
    }

    if (resourceToken->IsFailed()) {
        return ResourceFlightStatus::Failed;
    }

    return resourceToken->IsLoaded() ? ResourceFlightStatus::Loaded : ResourceFlightStatus::Pending;
}

bool ResourceFlight::IsFinished() const noexcept
{
    return !resourceToken || resourceToken->IsFinished();
}

std::variant<const RED4ext::CResource*, ResourceReadError>
ResourceFlight::Read(const char* expectedClass) const
{
    switch (GetStatus()) {
    case ResourceFlightStatus::LoaderUnavailable:
        return ResourceReadError::LoaderUnavailable;
    case ResourceFlightStatus::NoToken:
        return ResourceReadError::NoToken;
    case ResourceFlightStatus::Failed:
        return ResourceReadError::LoadFailed;
    case ResourceFlightStatus::Pending:
    case ResourceFlightStatus::NotSubmitted:
        return ResourceReadError::NotReady;
    case ResourceFlightStatus::Loaded:
        break;
    }

    const auto& resource = resourceToken->Get();

    if (!resource) {
        return ResourceReadError::InvalidResource;
    }

    if (resourceToken->path != requestedPath || resource->path != requestedPath) {
        return ResourceReadError::WrongPath;
    }

    auto* rtti = RED4ext::CRTTISystem::Get();
    const auto* expected = rtti ? rtti->GetClass(expectedClass) : nullptr;
    const auto* actual = resource->GetType();

    if (!expected || !actual || !actual->IsA(expected) || actual->GetSize() < expected->GetSize()) {
        return ResourceReadError::WrongType;
    }

    return resource.GetPtr();
}

} // namespace IronFixer
