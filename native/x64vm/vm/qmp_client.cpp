#include "vm/qmp_client.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cctype>
#include <cstdio>
#include <cstring>

namespace x64vm {

// ------------------------------ JSON parser -------------------------------
static void skip_ws(const std::string& s, size_t& i) {
  while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) i++;
}

static bool parse_string_raw(const std::string& s, size_t& i, std::string& out) {
  if (i >= s.size() || s[i] != '"') return false;
  i++;
  out.clear();
  while (i < s.size() && s[i] != '"') {
    if (s[i] == '\\' && i + 1 < s.size()) {
      char c = s[++i];
      switch (c) {
        case 'n': out += '\n'; break;
        case 't': out += '\t'; break;
        case 'r': out += '\r'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'u': {
          // Keep it simple: decode BMP code points, emit UTF-8.
          if (i + 4 >= s.size()) return false;
          unsigned cp = 0;
          for (int k = 1; k <= 4; k++) {
            char h = s[i + k];
            cp <<= 4;
            if (h >= '0' && h <= '9') cp |= h - '0';
            else if (h >= 'a' && h <= 'f') cp |= h - 'a' + 10;
            else if (h >= 'A' && h <= 'F') cp |= h - 'A' + 10;
            else return false;
          }
          i += 4;
          if (cp < 0x80) out += char(cp);
          else if (cp < 0x800) {
            out += char(0xC0 | (cp >> 6));
            out += char(0x80 | (cp & 0x3F));
          } else {
            out += char(0xE0 | (cp >> 12));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
          }
          break;
        }
        default: out += c; break;
      }
      i++;
    } else {
      out += s[i++];
    }
  }
  if (i >= s.size()) return false;
  i++;  // closing quote
  return true;
}

bool JsonValue::parse(const std::string& s, size_t& i, JsonValue& out) {
  skip_ws(s, i);
  if (i >= s.size()) return false;
  char c = s[i];
  if (c == '{') {
    out.type = Object;
    i++;
    skip_ws(s, i);
    if (i < s.size() && s[i] == '}') { i++; return true; }
    while (i < s.size()) {
      skip_ws(s, i);
      std::string key;
      if (!parse_string_raw(s, i, key)) return false;
      skip_ws(s, i);
      if (i >= s.size() || s[i] != ':') return false;
      i++;
      JsonValue v;
      if (!parse(s, i, v)) return false;
      out.obj[key] = std::move(v);
      skip_ws(s, i);
      if (i < s.size() && s[i] == ',') { i++; continue; }
      if (i < s.size() && s[i] == '}') { i++; return true; }
      return false;
    }
    return false;
  }
  if (c == '[') {
    out.type = Array;
    i++;
    skip_ws(s, i);
    if (i < s.size() && s[i] == ']') { i++; return true; }
    while (i < s.size()) {
      JsonValue v;
      if (!parse(s, i, v)) return false;
      out.arr.push_back(std::move(v));
      skip_ws(s, i);
      if (i < s.size() && s[i] == ',') { i++; continue; }
      if (i < s.size() && s[i] == ']') { i++; return true; }
      return false;
    }
    return false;
  }
  if (c == '"') {
    out.type = String;
    return parse_string_raw(s, i, out.str);
  }
  if (c == 't' && s.compare(i, 4, "true") == 0) { out.type = Bool; out.b = true; i += 4; return true; }
  if (c == 'f' && s.compare(i, 5, "false") == 0) { out.type = Bool; out.b = false; i += 5; return true; }
  if (c == 'n' && s.compare(i, 4, "null") == 0) { out.type = Null; i += 4; return true; }
  // number
  {
    size_t start = i;
    if (i < s.size() && (s[i] == '-' || s[i] == '+')) i++;
    bool digits = false;
    while (i < s.size() && (isdigit((unsigned char)s[i]) || s[i] == '.' ||
                            s[i] == 'e' || s[i] == 'E' || s[i] == '-' || s[i] == '+')) {
      if (isdigit((unsigned char)s[i])) digits = true;
      i++;
    }
    if (!digits) return false;
    out.type = Number;
    out.num = strtod(s.substr(start, i - start).c_str(), nullptr);
    return true;
  }
}

// --------------------------- JSON serializer ------------------------------
static void escape_into(const std::string& in, std::string& out) {
  out += '"';
  for (char c : in) {
    switch (c) {
      case '"':  out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if ((unsigned char)c < 0x20) {
          char buf[8];
          snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          out += c;
        }
    }
  }
  out += '"';
}

std::string JsonValue::serialize() const {
  std::string out;
  switch (type) {
    case Null:   out = "null"; break;
    case Bool:   out = b ? "true" : "false"; break;
    case Number: {
      char buf[64];
      if (num == (double)(long long)num)
        snprintf(buf, sizeof(buf), "%lld", (long long)num);
      else
        snprintf(buf, sizeof(buf), "%.17g", num);
      out = buf;
      break;
    }
    case String: escape_into(str, out); break;
    case Array: {
      out = "[";
      for (size_t k = 0; k < arr.size(); k++) {
        if (k) out += ",";
        out += arr[k].serialize();
      }
      out += "]";
      break;
    }
    case Object: {
      out = "{";
      bool first = true;
      for (const auto& kv : obj) {
        if (!first) out += ",";
        first = false;
        escape_into(kv.first, out);
        out += ":";
        out += kv.second.serialize();
      }
      out += "}";
      break;
    }
  }
  return out;
}

// ------------------------------ QMP session -------------------------------
QmpClient::~QmpClient() { close(); }

void QmpClient::close_locked() {
  if (fd_ >= 0) { ::close(fd_); fd_ = -1; }
}

void QmpClient::close() {
  std::lock_guard<std::mutex> g(mu_);
  close_locked();
}

bool QmpClient::connect(const std::string& socket_path, int timeout_ms) {
  std::lock_guard<std::mutex> g(mu_);
  close_locked();
  fd_ = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd_ < 0) return false;
  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  if (socket_path.size() >= sizeof(addr.sun_path)) { close_locked(); return false; }
  strncpy(addr.sun_path, socket_path.c_str(), sizeof(addr.sun_path) - 1);

  // non-blocking connect with timeout
  fcntl(fd_, F_SETFL, O_NONBLOCK);
  int rc = ::connect(fd_, (sockaddr*)&addr, sizeof(addr));
  if (rc < 0 && errno != EINPROGRESS) { close_locked(); return false; }
  if (rc < 0) {
    pollfd p{fd_, POLLOUT, 0};
    if (poll(&p, 1, timeout_ms) <= 0) { close_locked(); return false; }
    int err = 0; socklen_t len = sizeof(err);
    getsockopt(fd_, SOL_SOCKET, SO_ERROR, &err, &len);
    if (err) { close_locked(); return false; }
  }
  fcntl(fd_, F_SETFL, 0);

  JsonValue greet;
  if (!recv_json(greet, timeout_ms)) { close_locked(); return false; }
  if (!greet.get("QMP")) { close_locked(); return false; }

  if (!send_line("{\"execute\":\"qmp_capabilities\"}")) { close_locked(); return false; }
  JsonValue resp;
  if (!recv_json(resp, timeout_ms)) { close_locked(); return false; }
  if (!resp.get("return")) { close_locked(); return false; }
  return true;
}

bool QmpClient::send_line(const std::string& line) {
  std::string data = line + "\n";
  size_t off = 0;
  while (off < data.size()) {
    ssize_t n = ::send(fd_, data.data() + off, data.size() - off, MSG_NOSIGNAL);
    if (n <= 0) return false;
    off += (size_t)n;
  }
  return true;
}

bool QmpClient::recv_json(JsonValue& out, int timeout_ms) {
  // QMP sends one JSON object per line.
  std::string buf;
  char tmp[4096];
  for (;;) {
    size_t nl = buf.find('\n');
    if (nl != std::string::npos) {
      std::string line = buf.substr(0, nl);
      buf.erase(0, nl + 1);
      size_t i = 0;
      return JsonValue::parse(line, i, out);
    }
    pollfd p{fd_, POLLIN, 0};
    int pr = poll(&p, 1, timeout_ms);
    if (pr <= 0) return false;
    ssize_t n = ::recv(fd_, tmp, sizeof(tmp), 0);
    if (n <= 0) return false;
    buf.append(tmp, (size_t)n);
    if (buf.size() > (8u << 20)) return false;  // 8 MiB sanity cap
  }
}

bool QmpClient::execute_locked(const std::string& cmd, JsonValue* return_val,
                               std::string* error, const std::string& extra_args_json) {
  if (fd_ < 0) { if (error) *error = "not connected"; return false; }
  std::string line = "{\"execute\":\"" + cmd + "\"";
  if (!extra_args_json.empty()) line += ",\"arguments\":" + extra_args_json;
  line += "}";
  if (!send_line(line)) { if (error) *error = "send failed"; return false; }
  JsonValue resp;
  if (!recv_json(resp, 5000)) { if (error) *error = "no response"; return false; }
  if (const JsonValue* r = resp.get("return")) {
    if (return_val) *return_val = *r;
    return true;
  }
  if (const JsonValue* e = resp.get("error")) {
    if (error) {
      const JsonValue* desc = e->get("desc");
      *error = desc ? desc->as_string() : "qmp error";
    }
    return false;
  }
  if (error) *error = "unrecognized response";
  return false;
}

bool QmpClient::execute(const std::string& cmd, JsonValue* return_val,
                        std::string* error, const std::string& extra_args_json) {
  std::lock_guard<std::mutex> g(mu_);
  return execute_locked(cmd, return_val, error, extra_args_json);
}

}  // namespace x64vm
