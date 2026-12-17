#pragma once

#include <core/base/error.hpp>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace b_music_base_ncm {

struct NimCredentials {
  std::string app_key;
  std::string account;
  std::string token;
};

struct NimChatroomMessage {
  int type = 0;
  std::string attach;
  std::string text;
  std::string from;
  std::int64_t time = 0;
};

enum class NimChatroomState : std::uint8_t {
  Idle = 0,
  Connecting = 1,
  Connected = 2,
  Failed = 3,
};

class NimChatroom {
public:
  using MessageHandler = std::function<void(NimChatroomMessage)>;

  NimChatroom() = default;
  ~NimChatroom();

  NimChatroom(const NimChatroom &) = delete;
  NimChatroom &operator=(const NimChatroom &) = delete;

  void start(NimCredentials credentials, std::string chatroom_id,
             std::string nickname, MessageHandler handler);
  void stop();
  [[nodiscard]] NimChatroomState state() const noexcept;
  [[nodiscard]] std::string last_error() const;

  struct Shared {
    NimCredentials credentials;
    std::string chatroom_id;
    std::string nickname;
    std::string device_id;
    MessageHandler handler;
    std::atomic<NimChatroomState> state{NimChatroomState::Idle};
    mutable std::mutex mutex;
    std::string last_error;
  };

private:
  std::shared_ptr<Shared> shared_;
  std::jthread worker_;
};

}
