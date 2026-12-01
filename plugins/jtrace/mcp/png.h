#pragma once

// A small PNG writer (8-bit RGB) with its own deflate, for the MCP server's previews: no zlib. The
// compressor only finds runs (a byte repeating the one three back, i.e. a run of one colour), which
// is all a scope picture on black needs; everything else is a literal, in deflate's fixed codes.

#include <cstdint>
#include <string>
#include <vector>

namespace jtrace::mcp {

namespace png_detail {

inline uint32_t crc32(const uint8_t *data, size_t n, uint32_t crc = 0) {
   static uint32_t table[256] = {};
   static bool ready = false;
   if (!ready) {
      for (uint32_t i = 0; i < 256; ++i) {
         uint32_t c = i;
         for (int k = 0; k < 8; ++k)
            c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
         table[i] = c;
      }
      ready = true;
   }
   crc = ~crc;
   for (size_t i = 0; i < n; ++i)
      crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
   return ~crc;
}

class Bits {
public:
   std::vector<uint8_t> bytes;
   // Least significant bit first, as deflate packs everything but Huffman codes.
   void put(uint32_t value, int count) {
      for (int i = 0; i < count; ++i) {
         if (bit_ == 0)
            bytes.push_back(0);
         if (value >> i & 1)
            bytes.back() |= uint8_t(1u << bit_);
         bit_ = (bit_ + 1) & 7;
      }
   }
   // A Huffman code, most significant bit first.
   void code(uint32_t code, int length) {
      for (int i = length - 1; i >= 0; --i)
         put(code >> i & 1, 1);
   }

private:
   int bit_ = 0;
};

// Deflate's fixed literal/length codes.
inline void literal(Bits &b, int symbol) {
   if (symbol < 144)
      b.code(0x30 + symbol, 8);
   else if (symbol < 256)
      b.code(0x190 + symbol - 144, 9);
   else if (symbol < 280)
      b.code(symbol - 256, 7);
   else
      b.code(0xC0 + symbol - 280, 8);
}

// A match of `length` (3..258) bytes at distance `distance` (1..4).
inline void match(Bits &b, int length, int distance) {
   static const int base[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
   static const int extra[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
   int i = 28;
   while (base[i] > length)
      --i;
   literal(b, 257 + i);
   b.put(uint32_t(length - base[i]), extra[i]);
   b.code(uint32_t(distance - 1), 5); // distance codes 0..3 are distances 1..4, no extra bits
}

inline std::vector<uint8_t> zlibCompress(const std::vector<uint8_t> &data) {
   Bits b;
   b.bytes = {0x78, 0x01};
   b.put(1, 1); // final block
   b.put(1, 2); // fixed Huffman
   size_t i = 0;
   while (i < data.size()) {
      // A run: bytes equal to the ones three back (one RGB pixel repeating).
      size_t run = 0;
      if (i >= 3)
         while (i + run < data.size() && run < 258 && data[i + run] == data[i + run - 3])
            ++run;
      if (run >= 3) {
         match(b, int(run), 3);
         i += run;
      } else {
         literal(b, data[i++]);
      }
   }
   literal(b, 256);
   uint32_t a = 1, c = 0;
   for (uint8_t v : data) {
      a = (a + v) % 65521;
      c = (c + a) % 65521;
   }
   const uint32_t adler = c << 16 | a;
   for (int k = 3; k >= 0; --k)
      b.bytes.push_back(uint8_t(adler >> (8 * k)));
   return b.bytes;
}

inline void chunk(std::vector<uint8_t> &out, const char *type, const std::vector<uint8_t> &body) {
   const uint32_t n = uint32_t(body.size());
   for (int k = 3; k >= 0; --k)
      out.push_back(uint8_t(n >> (8 * k)));
   std::vector<uint8_t> typed(type, type + 4);
   typed.insert(typed.end(), body.begin(), body.end());
   out.insert(out.end(), typed.begin(), typed.end());
   const uint32_t crc = crc32(typed.data(), typed.size());
   for (int k = 3; k >= 0; --k)
      out.push_back(uint8_t(crc >> (8 * k)));
}

} // namespace png_detail

// Encodes `rgb` (width * height * 3 bytes, top row first) as a PNG.
inline std::vector<uint8_t> encodePng(const std::vector<uint8_t> &rgb, int width, int height) {
   std::vector<uint8_t> out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
   std::vector<uint8_t> header;
   for (uint32_t v : {uint32_t(width), uint32_t(height)})
      for (int k = 3; k >= 0; --k)
         header.push_back(uint8_t(v >> (8 * k)));
   header.insert(header.end(), {8, 2, 0, 0, 0}); // 8-bit RGB
   png_detail::chunk(out, "IHDR", header);
   std::vector<uint8_t> raw;
   raw.reserve(size_t(height) * (width * 3 + 1));
   for (int y = 0; y < height; ++y) {
      raw.push_back(0); // no filter
      raw.insert(raw.end(), rgb.begin() + size_t(y) * width * 3, rgb.begin() + size_t(y + 1) * width * 3);
   }
   png_detail::chunk(out, "IDAT", png_detail::zlibCompress(raw));
   png_detail::chunk(out, "IEND", {});
   return out;
}

inline std::string base64(const std::vector<uint8_t> &data) {
   static const char *k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
   std::string out;
   size_t i = 0;
   for (; i + 2 < data.size(); i += 3) {
      const uint32_t v = uint32_t(data[i]) << 16 | uint32_t(data[i + 1]) << 8 | data[i + 2];
      out += k[v >> 18];
      out += k[v >> 12 & 63];
      out += k[v >> 6 & 63];
      out += k[v & 63];
   }
   if (i + 1 == data.size()) {
      const uint32_t v = uint32_t(data[i]) << 16;
      out += k[v >> 18];
      out += k[v >> 12 & 63];
      out += "==";
   } else if (i + 2 == data.size()) {
      const uint32_t v = uint32_t(data[i]) << 16 | uint32_t(data[i + 1]) << 8;
      out += k[v >> 18];
      out += k[v >> 12 & 63];
      out += k[v >> 6 & 63];
      out += '=';
   }
   return out;
}

} // namespace jtrace::mcp
