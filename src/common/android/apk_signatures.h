#pragma once
#include "common/paths.h"
#include <cstdint>
#include <vector>

namespace venture::android {
// The DER X.509 signing certificate of each current APK signer: the APK
// Signature Scheme v2/v3 signers, or the first certificate of each v1 signature
// member. Throws when the APK cannot be read or has no supported signer.
std::vector<std::vector<std::uint8_t>> signing_certificates(const fs::path &apk);
} // namespace venture::android
