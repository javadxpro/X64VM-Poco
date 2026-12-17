// Minimal QMP (JSON) client for controlling a QEMU process over AF_UNIX.
// Includes a small self-contained JSON parser for QMP responses (no
// third-party dependency; QMP grammar subset: objects, arrays, strings,
// numbers, booleans, null).
#pragma once
#include <string>
#include <map>
#include <mutex>
#include <vector>
#include <memory>

namespace x64vm {

// ---- tiny JSON value ------------------------------------------------------
struct JsonValue {
  enum Type { Null, Bool, Number, String, Array, Object };
  Type type = Null;
  bool b = false;
  double num = 0;
  std::string str;
  std::vector<JsonValue> arr;
  std::map<std::string, JsonValue> obj;

  const JsonValue* get(const std::string& key) const {
    auto it = obj.find(key);
    return it == obj.end() ? nullptr : &it->second;
  }
  bool is_null() const { return type == Null; }
  std::string as_string() const { return type == String ? str : std::string(); }
  double as_number() const { return type == Number ? num : 0; }
  bool as_bool() const { return type == Bool && b; }

  // Parses one JSON value; returns false on error. On success *end points
  // just past the value.
  static bool parse(const std::string& s, size_t& i, JsonValue& out);

  // Compact JSON serialization (inverse of parse).
  std::string serialize() const;
};

// ---- QMP session ----------------------------------------------------------
class QmpClient {
 public:
  QmpClient() = default;
  ~QmpClient();
  QmpClient(const QmpClient&) = delete;
  QmpClient& operator=(const QmpClient&) = delete;

  // Connect to unix socket path and perform qmp_capabilities handshake.
  bool connect(const std::string& socket_path, int timeout_ms = 3000);
  void close();
  bool connected() const { return fd_ >= 0; }

  // Execute a QMP command. On success returns true and stores the "return"
  // value (may be an empty object). On error stores message in *error.
  bool execute(const std::string& cmd, JsonValue* return_val = nullptr,
               std::string* error = nullptr,
               const std::string& extra_args_json = "");

 private:
  bool send_line(const std::string& line);
  bool recv_json(JsonValue& out, int timeout_ms);
  void close_locked();
  bool execute_locked(const std::string& cmd, JsonValue* return_val,
                      std::string* error, const std::string& extra_args_json);
  int fd_ = -1;
  // Serializes all public operations: the VM monitor thread and the JNI
  // frame-capture thread share one QMP connection.
  mutable std::mutex mu_;
};

}  // namespace x64vm
