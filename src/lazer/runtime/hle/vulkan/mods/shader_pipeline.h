#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

#include <vulkan/vulkan.h>

#include "common/log.h"
#include "lazer/common/mods.h"

namespace venture::vulkan {
class AlwaysVisibleShaderPipelines {
 public:
  AlwaysVisibleShaderPipelines(std::uint32_t count,
                               const VkGraphicsPipelineCreateInfo* info,
                               bool prepare_variants = false) {
    if (!count || !info) return;

    const auto rules = lazer::mods::shader_overrides();
    std::vector<Match> matches;
    for (std::uint32_t i = 0; i < count; ++i) {
      float strength = 0.0f;
      bool built_in_target = false;
      for (std::uint32_t j = 0; j < info[i].stageCount; ++j) {
        const auto& stage = info[i].pStages[j];
        if (stage.stage != VK_SHADER_STAGE_FRAGMENT_BIT || !stage.pName) continue;
        if (stage.pName == target_entry_point) {
          strength = std::max(strength, 1.0f);
          built_in_target = true;
        }
        for (const auto& rule : rules)
          if (rule.always_visible && rule.entry_point == stage.pName)
            strength = std::max(strength, rule.depth_bias_strength);
        if (prepare_variants && lazer::mods::is_shader_target(stage.pName))
          strength = std::max(strength, 1.0f);
      }
      if (strength > 0.0f) matches.push_back({i, strength, built_in_target});
    }
    if (matches.empty()) return;

    const std::size_t n = matches.size();
    pipelines_.assign(info, info + count);
    depth_states_.resize(n);
    rasterization_states_.resize(n);
    dynamic_states_.resize(n);
    dynamic_state_values_.resize(n);
    strengths_.resize(n);

    bool removed_dynamic_state = false;
    bool missing_state = false;
    bool dynamic_compare_op = false;

    for (std::size_t k = 0; k < n; ++k) {
      const auto index = matches[k].index;
      const auto& src = info[index];
      auto& dst = pipelines_[index];
      strengths_[k] = matches[k].strength;

      if (!src.pDepthStencilState || !src.pRasterizationState) {
        missing_state = true;
        continue;
      }
      if (has_dynamic_state(src.pDynamicState,
                            VK_DYNAMIC_STATE_DEPTH_COMPARE_OP_EXT)) {
        dynamic_compare_op = true;
        continue;
      }

      const VkCompareOp src_op = src.pDepthStencilState->depthCompareOp;
      const bool reversed_z = src_op == VK_COMPARE_OP_GREATER ||
                              src_op == VK_COMPARE_OP_GREATER_OR_EQUAL;

      depth_states_[k] = *src.pDepthStencilState;
      depth_states_[k].depthTestEnable = VK_TRUE;
      depth_states_[k].depthWriteEnable = VK_TRUE;
      depth_states_[k].depthCompareOp = VK_COMPARE_OP_ALWAYS;
      depth_states_[k].depthBoundsTestEnable = VK_FALSE;

      rasterization_states_[k] = *src.pRasterizationState;
      if (matches[k].built_in_target) {
        rasterization_states_[k].cullMode = VK_CULL_MODE_NONE;
      } else if (cull_back_faces_if_none &&
          rasterization_states_[k].cullMode == VK_CULL_MODE_NONE &&
          !has_dynamic_state(src.pDynamicState,
                             VK_DYNAMIC_STATE_CULL_MODE_EXT) &&
          !has_dynamic_state(src.pDynamicState,
                             VK_DYNAMIC_STATE_FRONT_FACE_EXT))
        rasterization_states_[k].cullMode = VK_CULL_MODE_BACK_BIT;
      rasterization_states_[k].depthBiasEnable = VK_TRUE;
      rasterization_states_[k].depthBiasConstantFactor =
          (reversed_z ? near_depth_bias : -near_depth_bias) * strengths_[k];
      rasterization_states_[k].depthBiasSlopeFactor = 0.0f;
      rasterization_states_[k].depthBiasClamp = 0.0f;

      dst.pDepthStencilState = &depth_states_[k];
      dst.pRasterizationState = &rasterization_states_[k];

      if (src.pDynamicState) {
        const auto& dyn = *src.pDynamicState;
        auto& remaining = dynamic_state_values_[k];
        remaining.reserve(dyn.dynamicStateCount);
        for (std::uint32_t j = 0; j < dyn.dynamicStateCount; ++j) {
          const VkDynamicState state = dyn.pDynamicStates[j];
          if (overridden_dynamic_state(state) ||
              (matches[k].built_in_target &&
               (state == VK_DYNAMIC_STATE_CULL_MODE_EXT ||
                state == VK_DYNAMIC_STATE_FRONT_FACE_EXT)))
            removed_dynamic_state = true;
          else
            remaining.push_back(state);
        }
        if (remaining.size() != dyn.dynamicStateCount) {
          dynamic_states_[k] = dyn;
          dynamic_states_[k].dynamicStateCount =
              static_cast<std::uint32_t>(remaining.size());
          dynamic_states_[k].pDynamicStates = remaining.data();
          dst.pDynamicState = &dynamic_states_[k];
        }
      }
      changed_ = true;
      variant_indices_.push_back(index);
    }

    if (changed_ && !reported_match_.exchange(true, std::memory_order_relaxed))
      log::info("vulkan", "Registered always-visible shader override applied");
    if (removed_dynamic_state &&
        !reported_dynamic_state_.exchange(true, std::memory_order_relaxed))
      log::info("vulkan",
                "Always-visible shader override made depth and bias state static for its pipeline");
    if (missing_state &&
        !reported_missing_state_.exchange(true, std::memory_order_relaxed))
      log::warn("vulkan",
                "Always-visible shader override skipped for a pipeline without static depth or rasterization state");
    if (dynamic_compare_op &&
        !reported_dynamic_compare_op_.exchange(true,
                                               std::memory_order_relaxed))
      log::warn("vulkan",
                "Always-visible shader override skipped for a pipeline with dynamic depth compare op (depth direction unknown)");
  }

  AlwaysVisibleShaderPipelines(const AlwaysVisibleShaderPipelines&) = delete;
  AlwaysVisibleShaderPipelines& operator=(const AlwaysVisibleShaderPipelines&) =
      delete;
  AlwaysVisibleShaderPipelines(AlwaysVisibleShaderPipelines&&) noexcept =
      default;
  AlwaysVisibleShaderPipelines& operator=(
      AlwaysVisibleShaderPipelines&&) noexcept = default;

  const VkGraphicsPipelineCreateInfo* data(
      const VkGraphicsPipelineCreateInfo* original) const {
    return changed_ ? pipelines_.data() : original;
  }

  const std::vector<std::uint32_t>& variant_indices() const {
    return variant_indices_;
  }

  VkGraphicsPipelineCreateInfo variant_info(std::uint32_t index) const {
    auto variant = pipelines_.at(index);
    variant.flags &=
        ~static_cast<VkPipelineCreateFlags>(VK_PIPELINE_CREATE_DERIVATIVE_BIT);
    variant.basePipelineHandle = VK_NULL_HANDLE;
    variant.basePipelineIndex = -1;
    return variant;
  }

 private:
  struct Match {
    std::uint32_t index{};
    float strength{};
    bool built_in_target{};
  };
  static constexpr std::string_view target_entry_point =
      "main_0000625c_8bf2bac7";
  static constexpr float near_depth_bias = 1.0e8f;
  static constexpr bool cull_back_faces_if_none = true;

  std::vector<VkGraphicsPipelineCreateInfo> pipelines_;
  std::vector<VkPipelineDepthStencilStateCreateInfo> depth_states_;
  std::vector<VkPipelineRasterizationStateCreateInfo> rasterization_states_;
  std::vector<VkPipelineDynamicStateCreateInfo> dynamic_states_;
  std::vector<std::vector<VkDynamicState>> dynamic_state_values_;
  std::vector<float> strengths_;
  std::vector<std::uint32_t> variant_indices_;
  bool changed_{};

  static bool has_dynamic_state(const VkPipelineDynamicStateCreateInfo* d,
                                VkDynamicState state) {
    if (!d) return false;
    for (std::uint32_t j = 0; j < d->dynamicStateCount; ++j)
      if (d->pDynamicStates[j] == state) return true;
    return false;
  }

  static bool overridden_dynamic_state(VkDynamicState state) {
    switch (state) {
      case VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE_EXT:
      case VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE_EXT:
      case VK_DYNAMIC_STATE_DEPTH_COMPARE_OP_EXT:
      case VK_DYNAMIC_STATE_DEPTH_BOUNDS_TEST_ENABLE_EXT:
      case VK_DYNAMIC_STATE_DEPTH_BIAS:
      case VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE_EXT:
        return true;
      default:
        return false;
    }
  }

  inline static std::atomic<bool> reported_match_{};
  inline static std::atomic<bool> reported_dynamic_state_{};
  inline static std::atomic<bool> reported_missing_state_{};
  inline static std::atomic<bool> reported_dynamic_compare_op_{};
};
}  // namespace venture::vulkan
