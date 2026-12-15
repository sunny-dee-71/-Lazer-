#include "common/android/apk_signatures.h"
#include "common/android/apk_salvage.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace venture::android {
namespace {
constexpr std::uint32_t kV2 = 0x7109871a, kV3 = 0xf05368c0;
constexpr char kMagic[] = "APK Sig Block 42";

std::uint16_t u16(const std::uint8_t *p) { return std::uint16_t(p[0] | p[1] << 8); }
std::uint32_t u32(const std::uint8_t *p) { return u16(p) | std::uint32_t(u16(p + 2)) << 16; }
std::uint64_t u64(const std::uint8_t *p) { return u32(p) | std::uint64_t(u32(p + 4)) << 32; }

// A bounds-checked little-endian view (APK signing block values and their
// length-prefixed sub-blocks are all little-endian).
struct Cursor {
  std::span<const std::uint8_t> bytes;
  std::size_t pos = 0;
  std::size_t remaining() const { return bytes.size() - pos; }
  void need(std::size_t n) const {
    if (n > remaining()) throw std::runtime_error("Malformed APK signature block");
  }
  std::uint32_t uint32() {
    need(4);
    const auto value = u32(bytes.data() + pos);
    pos += 4;
    return value;
  }
  Cursor slice() {
    const auto n = uint32();
    need(n);
    Cursor out{bytes.subspan(pos, n)};
    pos += n;
    return out;
  }
};

bool next_tlv(std::span<const std::uint8_t> &rest, std::uint8_t &tag,
              std::span<const std::uint8_t> &content, std::span<const std::uint8_t> &raw) {
  if (rest.size() < 2) return false;
  std::size_t at = 0;
  tag = rest[at++];
  std::size_t length = rest[at++];
  if (length & 0x80) {
    const auto count = length & 0x7f;
    if (count == 0 || count > 4 || at + count > rest.size()) return false;
    length = 0;
    for (std::size_t i = 0; i < count; ++i) length = (length << 8) | rest[at++];
  }
  if (at + length > rest.size()) return false;
  content = rest.subspan(at, length);
  raw = rest.first(at + length);
  rest = rest.subspan(at + length);
  return true;
}

// The first X.509 certificate in a PKCS#7 SignedData file (a v1 .RSA/.DSA/.EC
// member), as DER bytes.
std::vector<std::uint8_t> first_pkcs7_certificate(std::span<const std::uint8_t> data) {
  std::span<const std::uint8_t> outer = data, content, field, raw;
  std::uint8_t tag = 0;
  if (!next_tlv(outer, tag, content, raw) || tag != 0x30) return {};
  std::span<const std::uint8_t> content_info = content;
  if (!next_tlv(content_info, tag, content, raw) || tag != 0x06) return {};
  if (!next_tlv(content_info, tag, content, raw) || tag != 0xa0) return {};
  std::span<const std::uint8_t> explicit_body = content;
  if (!next_tlv(explicit_body, tag, content, raw) || tag != 0x30) return {};
  std::span<const std::uint8_t> signed_data = content;
  // version, digestAlgorithms, encapContentInfo, then certificates [0].
  if (!next_tlv(signed_data, tag, content, raw) || tag != 0x02) return {};
  if (!next_tlv(signed_data, tag, content, raw) || tag != 0x31) return {};
  if (!next_tlv(signed_data, tag, content, raw) || tag != 0x30) return {};
  std::span<const std::uint8_t> certs;
  if (!next_tlv(signed_data, tag, certs, raw) || tag != 0xa0) return {};
  while (!certs.empty()) {
    std::span<const std::uint8_t> cert_content;
    if (!next_tlv(certs, tag, cert_content, raw)) break;
    if (tag == 0x30) return std::vector<std::uint8_t>(raw.begin(), raw.end());
  }
  return {};
}

std::vector<std::vector<std::uint8_t>> scheme_certificates(const fs::path &apk) {
  std::ifstream in(apk, std::ios::binary);
  if (!in) throw std::runtime_error("APK cannot be read");
  in.seekg(0, std::ios::end);
  const std::streamoff end = in.tellg();
  if (end <= 0) return {};
  const auto length = std::uint64_t(end);
  const auto tail_size = std::size_t(std::min<std::uint64_t>(length, 65557));
  std::vector<std::uint8_t> tail(tail_size);
  in.seekg(std::streamoff(length - tail_size));
  if (!in.read(reinterpret_cast<char *>(tail.data()), std::streamsize(tail.size()))) return {};
  for (std::ptrdiff_t p = std::ptrdiff_t(tail_size) - 22; p >= 0; --p) {
    if (u32(&tail[std::size_t(p)]) != 0x06054b50) continue;
    if (std::uint32_t(p + 22 + u16(&tail[std::size_t(p) + 20])) != tail_size) continue;
    const auto cd = std::uint64_t(u32(&tail[std::size_t(p) + 16]));
    if (cd < 24) break;
    std::array<std::uint8_t, 24> footer{};
    in.seekg(std::streamoff(cd - 24));
    if (!in.read(reinterpret_cast<char *>(footer.data()), std::streamsize(footer.size()))) break;
    const auto size = u64(footer.data());
    if (std::string_view(reinterpret_cast<const char *>(footer.data() + 8), 16) != kMagic) break;
    if (size < 24 || size > 16u * 1024 * 1024 || size + 8 > cd)
      throw std::runtime_error("Invalid APK signing block");
    std::vector<std::uint8_t> block(std::size_t(size) + 8);
    in.seekg(std::streamoff(cd - size - 8));
    if (!in.read(reinterpret_cast<char *>(block.data()), std::streamsize(block.size())))
      throw std::runtime_error("Invalid APK signing block");
    if (u64(block.data()) != size) throw std::runtime_error("Signing block size mismatch");
    std::vector<std::vector<std::uint8_t>> v2;
    // The block ends with a duplicate size and the magic, and Java's limit is
    // an exclusive end index: pairs cover size - 24 bytes after the first size.
    Cursor pairs{std::span<const std::uint8_t>(block).subspan(8, std::size_t(size) - 24)};
    while (pairs.remaining() > 0) {
      if (pairs.remaining() < 8) throw std::runtime_error("Truncated signing pair");
      const auto n = u64(pairs.bytes.data() + pairs.pos);
      pairs.pos += 8;
      if (n < 4 || n > pairs.remaining()) throw std::runtime_error("Invalid signing pair");
      const auto stop = pairs.pos + std::size_t(n);
      const auto id = pairs.uint32();
      if (id == kV2 || id == kV3) {
        Cursor pair{std::span<const std::uint8_t>(pairs.bytes.data() + pairs.pos, stop - pairs.pos)};
        Cursor signers = pair.slice();
        std::vector<std::vector<std::uint8_t>> certs;
        while (signers.remaining() > 0) {
          Cursor signer = signers.slice();
          Cursor signed_data = signer.slice();
          signed_data.slice();  // digests
          Cursor certificates = signed_data.slice();
          if (certificates.remaining() == 0)
            throw std::runtime_error("APK signer has no certificate");
          Cursor certificate = certificates.slice();
          certs.emplace_back(certificate.bytes.begin(), certificate.bytes.end());
        }
        if (!certs.empty()) {
          if (id == kV3) return certs;
          v2 = std::move(certs);
        }
      }
      pairs.pos = stop;
    }
    return v2;
  }
  return {};
}
} // namespace

std::vector<std::vector<std::uint8_t>> signing_certificates(const fs::path &apk) {
  auto certs = scheme_certificates(apk);
  if (!certs.empty()) return certs;
  for (const auto &member : signing_members(apk)) {
    auto cert = first_pkcs7_certificate(member.data);
    if (!cert.empty()) certs.push_back(std::move(cert));
  }
  if (certs.empty()) throw std::runtime_error("APK has no supported signing certificate");
  return certs;
}
} // namespace venture::android
