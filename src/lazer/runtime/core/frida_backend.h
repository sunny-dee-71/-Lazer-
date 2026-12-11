#pragma once

#include "lazer/runtime/core/mod_loader.h"

namespace venture {

class QuickJSFridaBackend final : public FridaScriptBackend {
 public:
  QuickJSFridaBackend();
  ~QuickJSFridaBackend() override;

  bool load(std::string_view owner, std::string_view name,
            std::string_view source, Handle& handle,
            std::string& error) override;
  bool set_enabled(std::string_view owner, Handle handle,
                   bool enabled, std::string& error) override;
  bool unload(std::string_view owner, Handle handle,
              std::string& error) override;

 private:
  struct Impl;
  Impl* impl_;
};

} // namespace venture
