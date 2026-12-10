#include <doctest/doctest.h>

#include "common/mods.h"
#include "hle/vulkan/mods/shader_pipeline.h"
#include "hle/vulkan/mods/shader_overrides.h"

#include <cstdint>
#include <type_traits>
#include <vector>

using namespace venture;

namespace {
template <typename Handle>
Handle fake_handle(std::uintptr_t value) {
  if constexpr (std::is_pointer_v<Handle>)
    return reinterpret_cast<Handle>(value);
  else
    return static_cast<Handle>(value);
}

std::vector<VkPipeline> destroyed_pipelines;
std::uintptr_t next_pipeline{100};

VkResult VKAPI_CALL create_variant(VkDevice, VkPipelineCache,
                                   std::uint32_t count,
                                   const VkGraphicsPipelineCreateInfo*,
                                   const VkAllocationCallbacks*,
                                   VkPipeline* output) {
  for (std::uint32_t i = 0; i < count; ++i)
    output[i] = fake_handle<VkPipeline>(next_pipeline++);
  return VK_SUCCESS;
}

void VKAPI_CALL destroy_variant(VkDevice, VkPipeline pipeline,
                                const VkAllocationCallbacks*) {
  destroyed_pipelines.push_back(pipeline);
}
}  // namespace

TEST_CASE("Mod shader rules prepare depth variants only for matching entry points") {
  REQUIRE(mods::register_shader_override("test.visibility", "mod_fragment",
                                         true, 0.5f));
  VkPipelineShaderStageCreateInfo stage{
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  stage.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  stage.pName = "mod_fragment";
  VkPipelineDepthStencilStateCreateInfo depth{
      VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  depth.depthCompareOp = VK_COMPARE_OP_LESS;
  VkPipelineRasterizationStateCreateInfo rasterization{
      VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  VkGraphicsPipelineCreateInfo pipeline{
      VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  pipeline.stageCount = 1;
  pipeline.pStages = &stage;
  pipeline.pDepthStencilState = &depth;
  pipeline.pRasterizationState = &rasterization;

  vulkan::AlwaysVisibleShaderPipelines override(1, &pipeline);
  const auto* adjusted = override.data(&pipeline);
  REQUIRE(adjusted != &pipeline);
  CHECK(adjusted->pDepthStencilState->depthCompareOp == VK_COMPARE_OP_ALWAYS);
  CHECK(adjusted->pRasterizationState->depthBiasConstantFactor < 0.0f);

  stage.pName = "unregistered_fragment";
  vulkan::AlwaysVisibleShaderPipelines no_match(1, &pipeline);
  CHECK(no_match.data(&pipeline) == &pipeline);
  CHECK(mods::remove_shader_override("test.visibility", "mod_fragment"));

  stage.pName = "mod_fragment";
  vulkan::AlwaysVisibleShaderPipelines removed(1, &pipeline);
  CHECK(removed.data(&pipeline) == &pipeline);
  CHECK(mods::is_shader_target("mod_fragment"));
  vulkan::AlwaysVisibleShaderPipelines prepared(1, &pipeline, true);
  REQUIRE(prepared.variant_indices().size() == 1);
  const auto variant = prepared.variant_info(0);
  CHECK(variant.pDepthStencilState->depthCompareOp == VK_COMPARE_OP_ALWAYS);
}

TEST_CASE("Live shader override toggles resolve prepared variants immediately") {
  const VkDevice device = fake_handle<VkDevice>(1);
  const VkPipeline original = fake_handle<VkPipeline>(2);
  REQUIRE(mods::register_shader_override("test.live", "live_fragment", true,
                                         1.0f));

  VkPipelineShaderStageCreateInfo stage{
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  stage.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  stage.pName = "live_fragment";
  VkPipelineDepthStencilStateCreateInfo depth{
      VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  VkPipelineRasterizationStateCreateInfo rasterization{
      VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  VkGraphicsPipelineCreateInfo info{
      VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  info.stageCount = 1;
  info.pStages = &stage;
  info.pDepthStencilState = &depth;
  info.pRasterizationState = &rasterization;

  vulkan::shader_overrides::prepare(device, VK_NULL_HANDLE, 1, &info,
                                    &original, create_variant,
                                    destroy_variant);
  const VkPipeline variant =
      fake_handle<VkPipeline>(next_pipeline - 1);
  CHECK(vulkan::shader_overrides::resolve(device, original) == variant);
  CHECK(mods::remove_shader_override("test.live", "live_fragment"));
  CHECK(vulkan::shader_overrides::resolve(device, original) == original);
  vulkan::shader_overrides::destroy(device, original, destroy_variant);
  REQUIRE(destroyed_pipelines.size() == 1);
  CHECK(destroyed_pipelines.back() == variant);
}
