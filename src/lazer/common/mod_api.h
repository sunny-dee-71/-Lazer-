#pragma once

#include <stddef.h>
#include <stdint.h>

#define LAZER_MOD_API_VERSION 2

typedef enum LazerSettingValueTypeV2 {
  LAZER_SETTING_STRING = 1,
  LAZER_SETTING_NUMBER = 2
} LazerSettingValueTypeV2;

typedef struct LazerSettingValueV2 {
  LazerSettingValueTypeV2 type;
  const char* string_value;
  double number_value;
} LazerSettingValueV2;

typedef void (*LazerModuleCallbackV2)(void* user_data);
typedef void (*LazerSettingChangedV2)(
    void* user_data, const char* setting_id,
    const LazerSettingValueV2* value);

typedef struct LazerModuleV2 {
  uint32_t struct_size;
  const char* module_id;
  void* user_data;
  LazerModuleCallbackV2 on_enable;
  LazerModuleCallbackV2 on_disable;
  const char* const* setting_ids;
  uint32_t setting_count;
  LazerSettingChangedV2 on_setting_changed;
  const char* const* shader_targets;
  uint32_t shader_target_count;
} LazerModuleV2;

typedef struct LazerHostApiV2 {
  uint32_t struct_size;
  uint32_t api_version;
  void* context;
  int (*register_module)(void* context, const LazerModuleV2* module);
  int (*add_esp_shader)(void* context, const char* module_id,
                        const char* shader_name);
  int (*remove_esp_shader)(void* context, const char* module_id,
                           const char* shader_name);
  void (*log)(void* context, uint32_t level, const char* message);
  /* Appended fields are optional to older mods; check struct_size first.
     Integer-returning operations use 0 for success. */
  int (*read_bytes)(void* context, uint64_t guest_addr, uint8_t* out,
                    size_t size);
  int (*write_bytes)(void* context, uint64_t guest_addr, const uint8_t* data,
                     size_t size);
  uint64_t (*pattern_scan)(void* context, uint64_t start_addr, size_t size,
                           const char* ida_pattern);
  uint64_t (*get_module_base)(void* context, const char* module_name);
  uint64_t (*get_module_size)(void* context, const char* module_name);
  uint64_t (*alloc_guest_memory)(void* context, size_t size);
  int (*free_guest_memory)(void* context, uint64_t guest_addr);
  int (*call_guest_function)(void* context, uint64_t function_addr,
                             const uint64_t* args, size_t arg_count,
                             uint64_t* result);
} LazerHostApiV2;

typedef int (*LazerModInitV2)(const LazerHostApiV2* host);
