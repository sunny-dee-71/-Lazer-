// Child of the actual launcher's play command. No game runtime or headset.
#include "common/environment.h"
#include "common/paths.h"
#include <string>
#include <string_view>

int main(int argc, char** argv) {
  bool dev_identity_arg = false, local_account = false;
  for (int i = 1; i < argc; ++i) {
    dev_identity_arg |= std::string_view(argv[i]) == "--dev-identity";
    if (std::string_view(argv[i]) == "--account" && i + 1 < argc)
      local_account = std::string_view(argv[i + 1]) == "local";
  }
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::string_view(argv[i]) != "--game") continue;
    const auto value = [](const char* name) {
      const auto* v = venture::environment::getenv(name);
      return std::string(v ? v : "missing");
    };
    venture::paths::atomic_write(venture::paths::from_utf8(argv[i + 1]) / "launch-options.json",
        venture::Json{{"passthrough", value("VENTURE_PASSTHROUGH")},
                      {"devIdentityArg", dev_identity_arg},
                      {"localAccount", local_account},
                      {"pcAudio", value("VENTURE_PC_AUDIO")},
                      {"overlay", value("VENTURE_STATS_OVERLAY")},
                      {"textureCompression", value("VENTURE_TEXTURE_COMPRESSION")},
                      {"textureCompressionThreshold", value("VENTURE_TEXTURE_COMPRESSION_THRESHOLD")}}.dump());
    return 0;
  }
  return 2;
}
