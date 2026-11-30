/*
 * Copyright 2026 Erhan Bilgili
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 */

#ifndef VKD3D_NV_SHADER_H
#define VKD3D_NV_SHADER_H

#include <stdbool.h>
#include <vulkan/vulkan.h>

static inline bool vkd3d_nv_shader_supports_warp_op(const VkPhysicalDeviceVulkan11Properties *properties,
        unsigned int min_size, unsigned int max_size, bool ballot, bool ray_tracing, bool mesh)
{
    VkShaderStageFlags stages = VK_SHADER_STAGE_ALL_GRAPHICS | VK_SHADER_STAGE_COMPUTE_BIT;
    VkSubgroupFeatureFlags ops = VK_SUBGROUP_FEATURE_BASIC_BIT;

    if (ballot)
        ops |= VK_SUBGROUP_FEATURE_BALLOT_BIT;
    if (ray_tracing)
        stages |= VK_SHADER_STAGE_RAYGEN_BIT_KHR | VK_SHADER_STAGE_ANY_HIT_BIT_KHR |
                VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR | VK_SHADER_STAGE_MISS_BIT_KHR |
                VK_SHADER_STAGE_INTERSECTION_BIT_KHR | VK_SHADER_STAGE_CALLABLE_BIT_KHR;
    if (mesh)
        stages |= VK_SHADER_STAGE_TASK_BIT_EXT | VK_SHADER_STAGE_MESH_BIT_EXT;

    /* A device-wide opcode query has to cover every exposed shader stage. */
    return min_size >= 32 && max_size <= 128 && min_size <= max_size
            && !(min_size & (min_size - 1)) && !(max_size & (max_size - 1))
            && (properties->subgroupSupportedOperations & ops) == ops
            && (properties->subgroupSupportedStages & stages) == stages;
}

#endif
