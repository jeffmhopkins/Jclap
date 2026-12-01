#pragma once

// Just enough JSON for an MCP server: a value type, a parser and a writer. Numbers are doubles,
// objects keep their keys in order.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace jtrace::mcp {

class Json {
public:
   enum class Type { Null, Bool, Number, String, Array, Object };

   Json() = default;
   Json(std::nullptr_t) {}
   Json(bool b) : type_(Type::Bool), bool_(b) {}
   Json(double n) : type_(Type::Number), number_(n) {}
   Json(int n) : type_(Type::Number), number_(n) {}
   Json(const char *s) : type_(Type::String), string_(s) {}
   Json(std::string s) : type_(Type::String), string_(std::move(s)) {}

   static Json array() {
      Json j;
      j.type_ = Type::Array;
      return j;
   }
   static Json object() {
      Json j;
      j.type_ = Type::Object;
      return j;
   }

   Type type() const { return type_; }
   bool isNull() const { return type_ == Type::Null; }
   bool isBool() const { return type_ == Type::Bool; }
   bool isNumber() const { return type_ == Type::Number; }
   bool isString() const { return type_ == Type::String; }
   bool isArray() const { return type_ == Type::Array; }
   bool isObject() const { return type_ == Type::Object; }

   bool boolean() const { return bool_; }
   double number() const { return number_; }
   const std::string &string() const { return string_; }
   const std::vector<Json> &items() const { return items_; }
   const std::vector<std::pair<std::string, Json>> &members() const { return members_; }

   // Appends to an array.
   Json &push(Json v) {
      type_ = Type::Array;
      items_.push_back(std::move(v));
      return *this;
   }
   // Sets an object's member (replacing one of the same name).
   Json &set(const std::string &key, Json v) {
      type_ = Type::Object;
      for (auto &m : members_)
         if (m.first == key) {
            m.second = std::move(v);
            return *this;
         }
      members_.emplace_back(key, std::move(v));
      return *this;
   }
   // An object's member, or null.
   const Json &operator[](const std::string &key) const {
      static const Json none;
      for (const auto &m : members_)
         if (m.first == key)
            return m.second;
      return none;
   }
   bool has(const std::string &key) const {
      for (const auto &m : members_)
         if (m.first == key)
            return true;
      return false;
   }

   std::string dump() const {
      std::string out;
      write(out);
      return out;
   }

   // Parses `text`; false (and `error` set) if it isn't one whole JSON value.
   static bool parse(const std::string &text, Json &out, std::string &error) {
      size_t pos = 0;
      if (!parseValue(text, pos, out, error, 0))
         return false;
      skipSpace(text, pos);
      if (pos != text.size()) {
         error = "trailing characters";
         return false;
      }
      return true;
   }

private:
   void write(std::string &out) const {
      switch (type_) {
      case Type::Null:
         out += "null";
         break;
      case Type::Bool:
         out += bool_ ? "true" : "false";
         break;
      case Type::Number: {
         if (!std::isfinite(number_)) {
            out += "null";
            break;
         }
         char buf[32];
         if (number_ == std::floor(number_) && std::fabs(number_) < 1e15)
            std::snprintf(buf, sizeof(buf), "%.0f", number_);
         else
            std::snprintf(buf, sizeof(buf), "%.10g", number_);
         out += buf;
         break;
      }
      case Type::String:
         writeString(out, string_);
         break;
      case Type::Array:
         out += '[';
         for (size_t i = 0; i < items_.size(); ++i) {
            if (i)
               out += ',';
            items_[i].write(out);
         }
         out += ']';
         break;
      case Type::Object:
         out += '{';
         for (size_t i = 0; i < members_.size(); ++i) {
            if (i)
               out += ',';
            writeString(out, members_[i].first);
            out += ':';
            members_[i].second.write(out);
         }
         out += '}';
         break;
      }
   }

   static void writeString(std::string &out, const std::string &s) {
      out += '"';
      for (unsigned char c : s) {
         switch (c) {
         case '"':
            out += "\\\"";
            break;
         case '\\':
            out += "\\\\";
            break;
         case '\n':
            out += "\\n";
            break;
         case '\r':
            out += "\\r";
            break;
         case '\t':
            out += "\\t";
            break;
         default:
            if (c < 0x20) {
               char buf[8];
               std::snprintf(buf, sizeof(buf), "\\u%04x", c);
               out += buf;
            } else {
               out += char(c);
            }
         }
      }
      out += '"';
   }

   static void skipSpace(const std::string &t, size_t &p) {
      while (p < t.size() && (t[p] == ' ' || t[p] == '\t' || t[p] == '\n' || t[p] == '\r'))
         ++p;
   }

   static void appendUtf8(std::string &out, unsigned cp) {
      if (cp < 0x80) {
         out += char(cp);
      } else if (cp < 0x800) {
         out += char(0xC0 | (cp >> 6));
         out += char(0x80 | (cp & 0x3F));
      } else if (cp < 0x10000) {
         out += char(0xE0 | (cp >> 12));
         out += char(0x80 | ((cp >> 6) & 0x3F));
         out += char(0x80 | (cp & 0x3F));
      } else {
         out += char(0xF0 | (cp >> 18));
         out += char(0x80 | ((cp >> 12) & 0x3F));
         out += char(0x80 | ((cp >> 6) & 0x3F));
         out += char(0x80 | (cp & 0x3F));
      }
   }

   static bool parseHex4(const std::string &t, size_t &p, unsigned &v) {
      if (p + 4 > t.size())
         return false;
      v = 0;
      for (int i = 0; i < 4; ++i) {
         const char c = t[p++];
         v <<= 4;
         if (c >= '0' && c <= '9')
            v |= unsigned(c - '0');
         else if (c >= 'a' && c <= 'f')
            v |= unsigned(c - 'a' + 10);
         else if (c >= 'A' && c <= 'F')
            v |= unsigned(c - 'A' + 10);
         else
            return false;
      }
      return true;
   }

   static bool parseString(const std::string &t, size_t &p, std::string &out, std::string &error) {
      ++p; // the opening quote
      out.clear();
      while (p < t.size()) {
         const char c = t[p++];
         if (c == '"')
            return true;
         if (c != '\\') {
            out += c;
            continue;
         }
         if (p >= t.size())
            break;
         const char e = t[p++];
         switch (e) {
         case '"':
         case '\\':
         case '/':
            out += e;
            break;
         case 'b':
            out += '\b';
            break;
         case 'f':
            out += '\f';
            break;
         case 'n':
            out += '\n';
            break;
         case 'r':
            out += '\r';
            break;
         case 't':
            out += '\t';
            break;
         case 'u': {
            unsigned cp = 0;
            if (!parseHex4(t, p, cp)) {
               error = "bad \\u escape";
               return false;
            }
            if (cp >= 0xD800 && cp < 0xDC00 && p + 6 <= t.size() && t[p] == '\\' && t[p + 1] == 'u') {
               size_t q = p + 2;
               unsigned low = 0;
               if (parseHex4(t, q, low) && low >= 0xDC00 && low < 0xE000) {
                  cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                  p = q;
               }
            }
            appendUtf8(out, cp);
            break;
         }
         default:
            error = "bad escape";
            return false;
         }
      }
      error = "unterminated string";
      return false;
   }

   static bool parseValue(const std::string &t, size_t &p, Json &out, std::string &error, int depth) {
      if (depth > 64) {
         error = "too deeply nested";
         return false;
      }
      skipSpace(t, p);
      if (p >= t.size()) {
         error = "unexpected end";
         return false;
      }
      const char c = t[p];
      if (c == '{') {
         out = object();
         ++p;
         skipSpace(t, p);
         if (p < t.size() && t[p] == '}') {
            ++p;
            return true;
         }
         for (;;) {
            skipSpace(t, p);
            if (p >= t.size() || t[p] != '"') {
               error = "expected a key";
               return false;
            }
            std::string key;
            if (!parseString(t, p, key, error))
               return false;
            skipSpace(t, p);
            if (p >= t.size() || t[p] != ':') {
               error = "expected ':'";
               return false;
            }
            ++p;
            Json v;
            if (!parseValue(t, p, v, error, depth + 1))
               return false;
            out.set(key, std::move(v));
            skipSpace(t, p);
            if (p < t.size() && t[p] == ',') {
               ++p;
               continue;
            }
            if (p < t.size() && t[p] == '}') {
               ++p;
               return true;
            }
            error = "expected ',' or '}'";
            return false;
         }
      }
      if (c == '[') {
         out = array();
         ++p;
         skipSpace(t, p);
         if (p < t.size() && t[p] == ']') {
            ++p;
            return true;
         }
         for (;;) {
            Json v;
            if (!parseValue(t, p, v, error, depth + 1))
               return false;
            out.push(std::move(v));
            skipSpace(t, p);
            if (p < t.size() && t[p] == ',') {
               ++p;
               continue;
            }
            if (p < t.size() && t[p] == ']') {
               ++p;
               return true;
            }
            error = "expected ',' or ']'";
            return false;
         }
      }
      if (c == '"') {
         std::string s;
         if (!parseString(t, p, s, error))
            return false;
         out = Json(std::move(s));
         return true;
      }
      if (t.compare(p, 4, "true") == 0) {
         p += 4;
         out = Json(true);
         return true;
      }
      if (t.compare(p, 5, "false") == 0) {
         p += 5;
         out = Json(false);
         return true;
      }
      if (t.compare(p, 4, "null") == 0) {
         p += 4;
         out = Json();
         return true;
      }
      const char *start = t.c_str() + p;
      char *end = nullptr;
      const double n = std::strtod(start, &end);
      if (end == start) {
         error = "unexpected character";
         return false;
      }
      p += size_t(end - start);
      out = Json(n);
      return true;
   }

   Type type_ = Type::Null;
   bool bool_ = false;
   double number_ = 0.0;
   std::string string_;
   std::vector<Json> items_;
   std::vector<std::pair<std::string, Json>> members_;
};

} // namespace jtrace::mcp
