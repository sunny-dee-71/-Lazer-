#pragma once

#include <cstdint>
#include <vulkan/vulkan.h>

namespace venture::vulkan::shader_overrides {
bool has_targets();
void prepare(VkDevice device, VkPipelineCache cache, std::uint32_t count,
             const VkGraphicsPipelineCreateInfo* info,
             const VkPipeline* pipelines,
             PFN_vkCreateGraphicsPipelines create_pipeline,
             PFN_vkDestroyPipeline destroy_pipeline);
VkPipeline resolve(VkDevice device, VkPipeline pipeline);
void destroy(VkDevice device, VkPipeline pipeline,
             PFN_vkDestroyPipeline destroy_pipeline);
}  // namespace venture::vulkan::shader_overrides
