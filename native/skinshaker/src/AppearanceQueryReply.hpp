#pragma once

#include <atomic>
#include <memory>
#include <stop_token>
#include <string>

namespace SkinShaker {

/** [Temporary] Value-only response for the CET experiment. One command owns one mailbox.
 * The latest command replaces it; no log buffering or native handle is involved.
 */
class AppearanceQueryReply {
  public:
    /** [ThreadSafe] Publish the command's display text. A cancelled command is never readable. */
    void Publish(std::string text)
    {
        message.store(std::make_shared<const std::string>(std::move(text)));
    }

    /** [ThreadSafe] Cancel command demand; callbacks cancel the associated operation. */
    void Cancel() noexcept
    {
        relevance.request_stop();
    }

    /** [ThreadSafe] Get the command relevance token. */
    [[nodiscard]] std::stop_token Token() const noexcept
    {
        return relevance.get_token();
    }

    /** [ThreadSafe] Return the immutable latest response or pending/cancelled status. */
    [[nodiscard]] std::string Read() const
    {
        if (relevance.stop_requested()) {
            return "Cancelled or superseded; submit a new command.";
        }

        const auto text = message.load();
        return text ? *text : "Pending; read the result again shortly.";
    }

  private:
    std::stop_source relevance;
    std::atomic<std::shared_ptr<const std::string>> message;
};

} // namespace SkinShaker
