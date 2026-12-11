#include "lazer/runtime/hle/vulkan/mods/shader_overrides.h"

#include "common/log.h"
#include "lazer/common/mods.h"
#include "lazer/runtime/hle/vulkan/mods/shader_pipeline.h"

#include <map>
#include <mutex>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace venture::vulkan::shader_overrides {
namespace {
struct VisibleVariant {
  VkPipeline pipeline{};
  std::vector<std::string> entry_points;
};
std::mutex variants_mutex;
std::map<std::pair<VkDevice, VkPipeline>, VisibleVariant> variants;
}  // namespace

bool has_targets() { return lazer::mods::has_shader_targets(); }

void prepare(VkDevice device, VkPipelineCache cache, std::uint32_t count,
             const VkGraphicsPipelineCreateInfo* info,
             const VkPipeline* pipelines,
             PFN_vkCreateGraphicsPipelines create_pipeline,
             PFN_vkDestroyPipeline destroy_pipeline) {
  if (!count || !info || !pipelines || !has_targets()) return;
  AlwaysVisibleShaderPipelines prepared(count, info, true);
  for (const auto index : prepared.variant_indices()) {
    if (index >= count || !pipelines[index]) continue;
    auto variant_info = prepared.variant_info(index);
    VkPipeline variant{};
    const auto result =
        create_pipeline(device, cache, 1, &variant_info, nullptr, &variant);
    if (result != VK_SUCCESS || !variant) {
      if (variant) destroy_pipeline(device, variant, nullptr);
      log::warn("vulkan",
                "Could not prepare an always-visible pipeline variant "
                "(VkResult {}).",
                int(result));
      continue;
    }

    VisibleVariant value;
    value.pipeline = variant;
    for (std::uint32_t stage_index = 0;
         stage_index < info[index].stageCount; ++stage_index) {
      const auto& stage = info[index].pStages[stage_index];
      if (stage.stage == VK_SHADER_STAGE_FRAGMENT_BIT && stage.pName &&
          lazer::mods::is_shader_target(stage.pName) &&
          std::ranges::find(value.entry_points, stage.pName) ==
              value.entry_points.end())
        value.entry_points.emplace_back(stage.pName);
    }
    if (value.entry_points.empty()) {
      destroy_pipeline(device, variant, nullptr);
      continue;
    }

    VkPipeline stale{};
    {
      std::lock_guard lock(variants_mutex);
      const auto key = std::pair{device, pipelines[index]};
      if (const auto existing = variants.find(key); existing != variants.end()) {
        stale = existing->second.pipeline;
        existing->second = std::move(value);
      } else {
        variants.emplace(key, std::move(value));
      }
    }
    if (stale) destroy_pipeline(device, stale, nullptr);
    log::info("vulkan", "Prepared live always-visible pipeline variant.");
  }
}

VkPipeline resolve(VkDevice device, VkPipeline pipeline) {
  if (!lazer::mods::has_active_shader_overrides()) return pipeline;
  std::lock_guard lock(variants_mutex);
  const auto found = variants.find({device, pipeline});
  if (found == variants.end()) return pipeline;
  return std::ranges::any_of(found->second.entry_points, [](const auto& name) {
           return lazer::mods::has_shader_override(name);
         })
             ? found->second.pipeline
             : pipeline;
}

void destroy(VkDevice device, VkPipeline pipeline,
             PFN_vkDestroyPipeline destroy_pipeline) {
  VkPipeline variant{};
  {
    std::lock_guard lock(variants_mutex);
    if (const auto found = variants.find({device, pipeline});
        found != variants.end()) {
      variant = found->second.pipeline;
      variants.erase(found);
    }
  }
  if (variant) destroy_pipeline(device, variant, nullptr);
}
}  // namespace venture::vulkan::shader_overrides
