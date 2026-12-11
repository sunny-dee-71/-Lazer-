set(LAZER_COMMON_SOURCES
  "${PROJECT_SOURCE_DIR}/src/lazer/common/mods.cpp"
  "${PROJECT_SOURCE_DIR}/src/lazer/common/rclone.cpp")

set(LAZER_LAUNCHER_CORE_SOURCES
  "${PROJECT_SOURCE_DIR}/src/lazer/launcher/vr_source.cpp")

set(LAZER_LAUNCHER_UI_SOURCES
  "${PROJECT_SOURCE_DIR}/src/lazer/launcher/rclone_setup.cpp"
  "${PROJECT_SOURCE_DIR}/src/lazer/launcher/ui/vr_source_view.cpp"
  "${PROJECT_SOURCE_DIR}/src/lazer/launcher/ui/modules/modules_app.cpp"
  "${PROJECT_SOURCE_DIR}/src/lazer/launcher/ui/modules/modules_tab.cpp"
  "${PROJECT_SOURCE_DIR}/src/lazer/launcher/ui/modules/modules_window.cpp")

set(LAZER_RUNTIME_CORE_SOURCES
  "${PROJECT_SOURCE_DIR}/src/lazer/runtime/core/frida_backend.cpp"
  "${PROJECT_SOURCE_DIR}/src/lazer/runtime/core/mod_loader.cpp")

set(LAZER_OVRPLATFORM_SOURCES
  "${PROJECT_SOURCE_DIR}/src/lazer/runtime/hle/ovrplatform/dev_provider.cpp")

set(LAZER_VULKAN_SOURCES
  "${PROJECT_SOURCE_DIR}/src/lazer/runtime/hle/vulkan/mods/shader_overrides.cpp")
