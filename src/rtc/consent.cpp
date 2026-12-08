#include "onesay/rtc/consent.hpp"

#include <limits>
#include <vector>

#include "onesay/control/crypto.hpp"
#include "onesay/control/errors.hpp"
#include "onesay/control/json.hpp"
#include "onesay/rtc/token_source.hpp"

namespace onesay::rtc {

namespace {

using control::generated::VisitorContentConsentState;

bool is_known_consent_state(VisitorContentConsentState s) noexcept {
  switch (s) {
    case VisitorContentConsentState::Granted:
    case VisitorContentConsentState::Denied:
    case VisitorContentConsentState::Withdrawn:
      return true;
  }
  return false;
}

bool parse_positive_consent_epoch(std::string_view raw, std::int64_t& out) noexcept {
  if (raw.empty() || raw.size() > 18u) return false;
  if (raw[0] < '1' || raw[0] > '9') return false;
  std::uint64_t acc = 0u;
  constexpr std::uint64_t kMax = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
  for (char ch : raw) {
    if (ch < '0' || ch > '9') return false;
    const auto d = static_cast<std::uint64_t>(ch - '0');
    if (acc > (kMax - d) / 10u) return false;
    acc = acc * 10u + d;
  }
  if (acc < 1u) return false;
  out = static_cast<std::int64_t>(acc);
  return true;
}

} // namespace

std::optional<ConsentSnapshot> parse_consent_snapshot(
    const std::optional<VisitorContentConsentState>& state,
    const std::optional<std::int64_t>& epoch) noexcept {
  if (!state.has_value() || !epoch.has_value() || *epoch < 1) {
    return std::nullopt;
  }
  if (!is_known_consent_state(*state)) {
    return std::nullopt;
  }
  return ConsentSnapshot{*state, *epoch};
}

std::optional<ConsentSnapshot> parse_consent_from_attributes(
    const std::map<std::string, std::string>& attributes) noexcept {
  try {
    if (attributes.empty()) return std::nullopt;
    const auto state_it = attributes.find(std::string(kConsentAttrContentDelivery));
    const auto epoch_it = attributes.find(std::string(kConsentAttrEpoch));
    if (state_it == attributes.end() || epoch_it == attributes.end()) {
      return std::nullopt;
    }
    VisitorContentConsentState parsed_state = VisitorContentConsentState::Denied;
    if (state_it->second == "granted") {
      parsed_state = VisitorContentConsentState::Granted;
    } else if (state_it->second == "denied") {
      parsed_state = VisitorContentConsentState::Denied;
    } else if (state_it->second == "withdrawn") {
      parsed_state = VisitorContentConsentState::Withdrawn;
    } else {
      return std::nullopt;
    }
    std::int64_t epoch = 0;
    if (!parse_positive_consent_epoch(epoch_it->second, epoch)) {
      return std::nullopt;
    }
    return ConsentSnapshot{parsed_state, epoch};
  } catch (...) {
    return std::nullopt;
  }
}

std::optional<ConsentSnapshot> parse_consent_from_jwt_claims(std::string_view token) noexcept {
  try {
    const std::size_t first_dot = token.find('.');
    if (first_dot == std::string_view::npos || first_dot == 0u) return std::nullopt;
    const std::size_t second_dot = token.find('.', first_dot + 1u);
    if (second_dot == std::string_view::npos || second_dot <= first_dot + 1u || second_dot + 1u >= token.size()) {
      return std::nullopt;
    }
    if (token.find('.', second_dot + 1u) != std::string_view::npos) {
      return std::nullopt;
    }

    const std::string_view payload_seg = token.substr(first_dot + 1u, second_dot - first_dot - 1u);
    auto decoded = control::base64url_decode(payload_seg);
    if (!decoded.has_value()) {
      return std::nullopt;
    }
    const std::string payload_str(decoded->begin(), decoded->end());
    const auto parsed = control::parse_json(payload_str);
    const auto* obj = std::get_if<control::generated::JsonObjectBox>(&parsed.value);
    if (!obj) return std::nullopt;
    const auto attr_it = obj->get().find("attributes");
    if (attr_it == obj->get().end()) return std::nullopt;
    const auto* attrs_box = std::get_if<control::generated::JsonObjectBox>(&attr_it->second.value);
    if (!attrs_box) return std::nullopt;
    std::map<std::string, std::string> attrs;
    for (const auto& kv : attrs_box->get()) {
      if (const auto* s = std::get_if<std::string>(&kv.second.value)) {
        attrs[kv.first] = *s;
      }
    }
    return parse_consent_from_attributes(attrs);
  } catch (...) {
    return std::nullopt;
  }
}

ConsentReducer::ConsentReducer(std::optional<ConsentSnapshot> initial) {
  if (initial.has_value() && initial->epoch >= 1 && is_known_consent_state(initial->state)) {
    current_ = *initial;
  }
}

VisitorContentConsentState ConsentReducer::effective_state() const noexcept {
  return current_.has_value() ? current_->state : VisitorContentConsentState::Denied;
}

std::int64_t ConsentReducer::effective_epoch() const noexcept {
  return current_.has_value() ? current_->epoch : 0;
}

bool ConsentReducer::apply(const ConsentSnapshot& incoming) noexcept {
  if (incoming.epoch < 1 || !is_known_consent_state(incoming.state)) {
    return false;
  }
  if (!current_.has_value()) {
    current_ = incoming;
    return true;
  }
  if (incoming.epoch > current_->epoch) {
    current_ = incoming;
    return true;
  }
  if (incoming.epoch < current_->epoch) {
    return false;
  }
  if (incoming.state == VisitorContentConsentState::Withdrawn
      && current_->state != VisitorContentConsentState::Withdrawn) {
    current_ = incoming;
    return true;
  }
  return false;
}

ConsentStateMachine::ConsentStateMachine(std::optional<ConsentSnapshot> initial)
    : impl_(std::make_shared<Impl>(initial)) {}

std::optional<ConsentSnapshot> ConsentStateMachine::current() const {
  std::lock_guard<std::mutex> lock(impl_->mu);
  return impl_->reducer.current();
}

VisitorContentConsentState ConsentStateMachine::effective_state() const {
  std::lock_guard<std::mutex> lock(impl_->mu);
  return impl_->reducer.effective_state();
}

std::int64_t ConsentStateMachine::effective_epoch() const {
  std::lock_guard<std::mutex> lock(impl_->mu);
  return impl_->reducer.effective_epoch();
}

bool ConsentStateMachine::apply(const ConsentSnapshot& incoming) {
  ConsentSnapshot latest{};
  std::vector<Subscriber> callbacks;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    if (!impl_->reducer.apply(incoming)) {
      return false;
    }
    latest = *impl_->reducer.current();
    callbacks.reserve(impl_->subscribers.size());
    for (const auto& kv : impl_->subscribers) {
      callbacks.push_back(kv.second);
    }
  }
  for (const auto& cb : callbacks) {
    cb(latest);
  }
  return true;
}

bool ConsentStateMachine::apply_attributes(const std::map<std::string, std::string>& attributes) {
  const auto snap = parse_consent_from_attributes(attributes);
  if (!snap.has_value()) return false;
  return apply(*snap);
}

bool ConsentStateMachine::apply_resource(const control::generated::VisitorContentConsentResource& resource) {
  const auto snap = parse_consent_snapshot(resource.state, resource.consent_epoch);
  if (!snap.has_value()) return false;
  return apply(*snap);
}

bool ConsentStateMachine::apply_jwt(std::string_view token) {
  const auto snap = parse_consent_from_jwt_claims(token);
  if (!snap.has_value()) return false;
  return apply(*snap);
}

ConsentStateMachine::Unsubscribe ConsentStateMachine::subscribe(bool emit_current, Subscriber cb) {
  if (!cb) {
    return []() {};
  }
  std::uint64_t id = 0u;
  std::optional<ConsentSnapshot> initial = std::nullopt;
  {
    std::lock_guard<std::mutex> lock(impl_->mu);
    id = ++impl_->next_sub_id;
    impl_->subscribers[id] = cb;
    if (emit_current) {
      initial = impl_->reducer.current();
    }
  }
  if (initial.has_value()) {
    cb(*initial);
  }
  std::weak_ptr<Impl> weak_impl = impl_;
  return [weak_impl = std::move(weak_impl), id]() {
    if (auto impl = weak_impl.lock()) {
      std::lock_guard<std::mutex> lock(impl->mu);
      impl->subscribers.erase(id);
    }
  };
}

void ConsentStateMachine::reset() {
  std::lock_guard<std::mutex> lock(impl_->mu);
  impl_->reducer.reset();
}

ConsentObserver::ConsentObserver(
    std::shared_ptr<ConsentStateMachine> state_machine,
    std::shared_ptr<TokenSource> token_source)
    : state_machine_(state_machine ? std::move(state_machine) : std::make_shared<ConsentStateMachine>()),
      token_source_(std::move(token_source)) {}

bool ConsentObserver::on_connected(const std::map<std::string, std::string>& local_attributes) {
  return state_machine_->apply_attributes(local_attributes);
}

bool ConsentObserver::on_reconnected(const std::map<std::string, std::string>& local_attributes) {
  return state_machine_->apply_attributes(local_attributes);
}

bool ConsentObserver::on_participant_attributes_changed(
    std::string_view participant_identity,
    std::string_view local_identity,
    const std::map<std::string, std::string>& participant_attributes,
    const std::map<std::string, std::string>& changed_attributes) {
  if (participant_identity.empty() || local_identity.empty() || participant_identity != local_identity) {
    return false;
  }
  std::map<std::string, std::string> merged = participant_attributes;
  for (const auto& kv : changed_attributes) {
    merged[kv.first] = kv.second;
  }
  return state_machine_->apply_attributes(merged);
}

control::generated::VisitorContentConsentResource ConsentObserver::grant_visitor_consent(
    std::string_view notice_version,
    std::string_view idempotency_key) {
  if (!token_source_) {
    throw control::OneSayError::invalid_input("consent observer has no attached guest TokenSource");
  }
  auto res = token_source_->grant_visitor_consent(notice_version, idempotency_key);
  state_machine_->apply_resource(res);
  return res;
}

control::generated::VisitorContentConsentResource ConsentObserver::withdraw_visitor_consent(
    std::string_view idempotency_key) {
  if (!token_source_) {
    throw control::OneSayError::invalid_input("consent observer has no attached guest TokenSource");
  }
  auto res = token_source_->withdraw_visitor_consent(idempotency_key);
  state_machine_->apply_resource(res);
  return res;
}

} // namespace onesay::rtc
