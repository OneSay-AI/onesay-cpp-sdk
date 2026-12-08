#pragma once
#ifndef ONESAY_RTC_CONSENT_HPP
#define ONESAY_RTC_CONSENT_HPP

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "onesay/control/generated/generated_models.hpp"

namespace onesay::rtc {

class TokenSource;

inline constexpr std::string_view kConsentAttrContentDelivery = "onesay.consent.content_delivery";
inline constexpr std::string_view kConsentAttrEpoch = "onesay.consent.epoch";

struct ConsentSnapshot {
  control::generated::VisitorContentConsentState state{
      control::generated::VisitorContentConsentState::Denied};
  std::int64_t epoch{0};

  bool operator==(const ConsentSnapshot& other) const noexcept {
    return state == other.state && epoch == other.epoch;
  }

  bool operator!=(const ConsentSnapshot& other) const noexcept {
    return !(*this == other);
  }
};

// Parses a typed optional (state, epoch) pair (rejects epoch < 1).
std::optional<ConsentSnapshot> parse_consent_snapshot(
    const std::optional<control::generated::VisitorContentConsentState>& state,
    const std::optional<std::int64_t>& epoch) noexcept;

// Parses a valid (state, epoch) pair from LiveKit participant attributes.
std::optional<ConsentSnapshot> parse_consent_from_attributes(
    const std::map<std::string, std::string>& attributes) noexcept;

// Extracts initial consent attributes from a participant JWT payload "attributes" claim
// WITHOUT inspecting or validating any wall-clock expiry claim.
std::optional<ConsentSnapshot> parse_consent_from_jwt_claims(std::string_view token) noexcept;

// Pure deterministic monotonic (state, epoch) consent reducer.
// Never regresses to a lower epoch; same-epoch transitions advance strictly toward Withdrawn.
class ConsentReducer {
 public:
  explicit ConsentReducer(std::optional<ConsentSnapshot> initial = std::nullopt);

  std::optional<ConsentSnapshot> current() const noexcept { return current_; }
  control::generated::VisitorContentConsentState effective_state() const noexcept;
  std::int64_t effective_epoch() const noexcept;

  bool apply(const ConsentSnapshot& incoming) noexcept;
  void reset() noexcept { current_.reset(); }

 private:
  std::optional<ConsentSnapshot> current_{std::nullopt};
};

// Thread-safe monotonic (state, epoch) consent state machine with subscriber notifications.
class ConsentStateMachine {
 public:
  using Subscriber = std::function<void(const ConsentSnapshot&)>;
  using Unsubscribe = std::function<void()>;

  explicit ConsentStateMachine(std::optional<ConsentSnapshot> initial = std::nullopt);

  std::optional<ConsentSnapshot> current() const;
  control::generated::VisitorContentConsentState effective_state() const;
  std::int64_t effective_epoch() const;

  bool apply(const ConsentSnapshot& incoming);
  bool apply_attributes(const std::map<std::string, std::string>& attributes);
  bool apply_resource(const control::generated::VisitorContentConsentResource& resource);
  bool apply_jwt(std::string_view token);

  // Registers cb to receive monotonic consent updates (invoked outside the mutex).
  // Returns an idempotent unsubscribe closure backed by weak_ptr (safe even after
  // ConsentStateMachine destruction).
  Unsubscribe subscribe(bool emit_current, Subscriber cb);

  void reset();

 private:
  struct Impl {
    mutable std::mutex mu;
    ConsentReducer reducer;
    std::uint64_t next_sub_id{0u};
    std::map<std::uint64_t, Subscriber> subscribers;

    explicit Impl(std::optional<ConsentSnapshot> initial) : reducer(initial) {}
  };

  std::shared_ptr<Impl> impl_;
};

// Non-intrusive LiveKit Room callback observer keeping ConsentStateMachine synchronized
// with local participant attributes without wrapping or hiding livekit::Room.
class ConsentObserver {
 public:
  explicit ConsentObserver(
      std::shared_ptr<ConsentStateMachine> state_machine = nullptr,
      std::shared_ptr<TokenSource> token_source = nullptr);

  const std::shared_ptr<ConsentStateMachine>& state_machine() const noexcept { return state_machine_; }

  // Synchronizes consent attributes on initial Room connection.
  bool on_connected(const std::map<std::string, std::string>& local_attributes);

  // Re-synchronizes consent attributes after a full or quick LiveKit reconnect.
  bool on_reconnected(const std::map<std::string, std::string>& local_attributes);

  // Explicit zero-side-effect handler during Room reconnecting (never tears down listeners or state).
  void on_reconnecting() const noexcept {}

  // Handles LiveKit participant attribute updates for the local participant.
  // Rejects empty participant or local identities (prevents "" == "" false match)
  // and merges participant_attributes with changed_attributes for partial diffs.
  bool on_participant_attributes_changed(
      std::string_view participant_identity,
      std::string_view local_identity,
      const std::map<std::string, std::string>& participant_attributes,
      const std::map<std::string, std::string>& changed_attributes);

  // Grants visitor content delivery consent via the attached guest TokenSource and advances state.
  control::generated::VisitorContentConsentResource grant_visitor_consent(
      std::string_view notice_version = {},
      std::string_view idempotency_key = {});

  // Withdraws visitor content delivery consent via the attached guest TokenSource and advances state.
  control::generated::VisitorContentConsentResource withdraw_visitor_consent(
      std::string_view idempotency_key = {});

 private:
  std::shared_ptr<ConsentStateMachine> state_machine_;
  std::shared_ptr<TokenSource> token_source_;
};

} // namespace onesay::rtc

#endif // ONESAY_RTC_CONSENT_HPP
