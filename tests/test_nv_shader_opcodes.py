#!/usr/bin/env python3
# Salkim modifications by Erhan Bilgili on 2026-11-17, 2026-11-28, 2026-11-29 and 2026-12-08.

"""Exercise production NVAPI opcode reporting on synthetic device capabilities.

The GPU test supplies the ray-tracing expectations. The opcode query and its
capability helpers come from production sources and run without a Vulkan device.
"""

import argparse
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def braced_block(source, signature):
    start = source.index(signature)
    opening = source.index("{", start)
    depth = 1
    for end in range(opening + 1, len(source)):
        if source[end] == "{":
            depth += 1
        elif source[end] == "}":
            depth -= 1
            if not depth:
                return source[start:end + 1]
    raise ValueError("Unterminated block: " + signature)


def raytracing_cases(test_source):
    header = "nv_shader_opcode_cases.h"
    if test_source is None:
        return (ROOT / "tests" / header).read_text()

    # Older revisions kept the expectations inside the GPU test.
    gpu_test = braced_block(test_source.read_text(), "void test_raytracing_lss_shader_opcode_support(void)")
    if f'#include "{header}"' in gpu_test:
        return test_source.with_name(header).read_text()
    requirements = braced_block(gpu_test, "    enum\n") + ";"
    if "DXR_1_1" not in requirements:
        requirements += "\n    enum { DXR_1_1 = 0 };"
    return "\n".join((requirements, braced_block(gpu_test, "    static const struct"),
                      braced_block(gpu_test, "    tests[] =") + ";"))


def generate(source, test_source):
    device = (ROOT / "libs/vkd3d/device.c").read_text()
    private = (ROOT / "libs/vkd3d/vkd3d_private.h").read_text()
    idl = (ROOT / "include/vkd3d_d3d12.idl").read_text()
    query = braced_block(source, "static BOOL STDMETHODCALLTYPE d3d12_device_vkd3d_ext_IsNvShaderExtnOpCodeSupported(")
    pieces = [PREFIX]
    for tier in ("D3D12_RAYTRACING_TIER", "D3D12_MESH_SHADER_TIER"):
        pieces.append(braced_block(idl, "typedef enum " + tier) + " " + tier + ";")
    pieces.extend((
        DEVICE,
        braced_block(device, "bool d3d12_device_supports_ray_tracing_tier_1_0("),
        braced_block(private, "static inline bool d3d12_device_supports_ray_queries("),
        braced_block(private, "static inline bool d3d12_device_supports_clusters("),
        braced_block(private, "static inline bool d3d12_device_supports_nv_global_timer("),
    ))
    if "d3d12_device_supports_nv_warp_ops(" in query:
        pieces.append(braced_block(source, "bool d3d12_device_supports_nv_warp_ops("))
    pieces.extend((query, CHECKS, RAYTRACING.replace("@CASES@", raytracing_cases(test_source)), WARP, MAIN))
    return "\n".join(pieces)


PREFIX = r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <inttypes.h>
#include "nvShaderExtnEnums.h"
#include "vkd3d_nv_shader.h"

#define STDMETHODCALLTYPE
#define TRACE(...) ((void)0)
#define TRUE 1
#define FALSE 0
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
typedef int BOOL;
typedef uint32_t UINT32;
"""

DEVICE = r"""
struct d3d12_device
{
    struct { struct { bool initialized; } nv_shader; } vendor_hacks;
    struct { bool KHR_shader_clock; } vk_info;
    struct
    {
        struct { bool WaveOps; unsigned int WaveLaneCountMin, WaveLaneCountMax; } options1;
        struct { D3D12_RAYTRACING_TIER RaytracingTier; } options5;
        struct { D3D12_MESH_SHADER_TIER MeshShaderTier; } options7;
    } d3d12_caps;
    struct
    {
        VkPhysicalDeviceVulkan11Properties vulkan_1_1_properties;
        VkPhysicalDeviceShaderClockFeaturesKHR shader_clock;
        VkPhysicalDeviceAccelerationStructureFeaturesKHR acceleration_structure_features;
        VkPhysicalDeviceRayTracingLinearSweptSpheresFeaturesNV ray_tracing_linear_swept_spheres_features_nv;
        VkPhysicalDeviceRayTracingInvocationReorderFeaturesNV ray_tracing_invocation_reorder_features_nv;
        VkPhysicalDeviceRayTracingPipelineFeaturesKHR ray_tracing_pipeline_features;
        VkPhysicalDeviceRayQueryFeaturesKHR ray_query_features;
        VkPhysicalDeviceClusterAccelerationStructureFeaturesNV cluster_features;
        VkPhysicalDeviceRayTracingPositionFetchFeaturesKHR ray_tracing_position_fetch_features;
    } device_info;
};
typedef struct d3d12_device d3d12_device_vkd3d_ext_iface;

static struct d3d12_device *d3d12_device_from_ID3D12DeviceExt(d3d12_device_vkd3d_ext_iface *iface)
{
    return iface;
}
"""

CHECKS = r"""
static unsigned int checks;

static void check_opcode(struct d3d12_device *device, unsigned int opcode, bool expected,
        const char *profile, unsigned int features)
{
    bool actual = !!d3d12_device_vkd3d_ext_IsNvShaderExtnOpCodeSupported(device, opcode);
    if (actual != expected)
    {
        fprintf(stderr, "%s: opcode %u, features %#x, tier %u, AS %u, initialized %u: got %u, expected %u\n",
                profile, opcode, features, device->d3d12_caps.options5.RaytracingTier,
                device->device_info.acceleration_structure_features.accelerationStructure,
                device->vendor_hacks.nv_shader.initialized, actual, expected);
        exit(EXIT_FAILURE);
    }
    checks++;
}
"""

RAYTRACING = r"""
static void test_raytracing(bool initialized, D3D12_RAYTRACING_TIER tier, bool has_as)
{
@CASES@
    const unsigned int feature_mask = SPHERES | LSS | PIPELINE | QUERY | SER | POSITION_FETCH | CLUSTERS;
    struct d3d12_device device = {0};
    unsigned int features, supported, i;

    device.vendor_hacks.nv_shader.initialized = initialized;
    device.d3d12_caps.options5.RaytracingTier = tier;
    device.device_info.acceleration_structure_features.accelerationStructure = has_as;

    for (features = 0; features <= feature_mask; features++)
    {
        device.device_info.ray_tracing_linear_swept_spheres_features_nv.spheres = !!(features & SPHERES);
        device.device_info.ray_tracing_linear_swept_spheres_features_nv.linearSweptSpheres = !!(features & LSS);
        device.device_info.ray_tracing_pipeline_features.rayTracingPipeline = !!(features & PIPELINE);
        device.device_info.ray_query_features.rayQuery = !!(features & QUERY);
        device.device_info.ray_tracing_position_fetch_features.rayTracingPositionFetch = !!(features & POSITION_FETCH);
        device.device_info.ray_tracing_invocation_reorder_features_nv.rayTracingInvocationReorder = !!(features & SER);
        device.device_info.cluster_features.clusterAccelerationStructure = !!(features & CLUSTERS);

        supported = features;
        if (!has_as || !(features & PIPELINE) || tier < D3D12_RAYTRACING_TIER_1_0)
            supported &= ~CLUSTERS;
        if (tier >= D3D12_RAYTRACING_TIER_1_1)
            supported |= DXR_1_1;
        if (features & (SPHERES | LSS))
            supported |= ANY_GEOMETRY;

        for (i = 0; i < ARRAY_SIZE(tests); i++)
        {
            bool expected = initialized && (supported & tests[i].requirements) == tests[i].requirements;
            check_opcode(&device, tests[i].opcode, expected, "ray tracing", features);
        }
        check_opcode(&device, UINT32_MAX, false, "ray tracing", features);
    }
}
"""

WARP = r"""
static void test_warp(bool initialized)
{
    enum
    {
        BASIC = VK_SUBGROUP_FEATURE_BASIC_BIT,
        BALLOT = VK_SUBGROUP_FEATURE_BALLOT_BIT,
        BASE = VK_SHADER_STAGE_ALL_GRAPHICS | VK_SHADER_STAGE_COMPUTE_BIT,
        ALL = VK_SHADER_STAGE_ALL,
    };
    enum { WAVE = 1, RT = 2, MESH = 4 };
    enum { NONE, LANE_ONLY, LANE_AND_VOTES };
    static const unsigned int vote_opcodes[] = {NV_EXTN_OP_VOTE_ALL, NV_EXTN_OP_VOTE_ANY, NV_EXTN_OP_VOTE_BALLOT};
    static const struct
    {
        const char *name;
        unsigned int min_lanes, max_lanes;
        VkSubgroupFeatureFlags ops;
        VkShaderStageFlags stages;
        unsigned int d3d_caps, expected;
    } profiles[] =
    {
        {"wave32",             32,  32, BASIC | BALLOT, BASE, WAVE,             LANE_AND_VOTES},
        {"wave64 to wave128",  64, 128, BASIC | BALLOT, ALL,  WAVE | RT | MESH, LANE_AND_VOTES},
        {"no D3D wave ops",    32,  32, BASIC | BALLOT, ALL,  RT | MESH,        NONE},
        {"basic only",         32,  64, BASIC,          ALL,  WAVE | RT | MESH, LANE_ONLY},
        {"ballot only",        32,  32, BALLOT,         ALL,  WAVE | RT | MESH, NONE},
        {"short wave",         16,  32, BASIC | BALLOT, ALL,  WAVE,             NONE},
        {"reversed range",     64,  32, BASIC | BALLOT, ALL,  WAVE,             NONE},
        {"wide wave",          32, 256, BASIC | BALLOT, ALL,  WAVE,             NONE},
        {"no compute stage",   32,  32, BASIC | BALLOT, BASE & ~VK_SHADER_STAGE_COMPUTE_BIT,    WAVE,        NONE},
        {"no fragment stage",  32,  32, BASIC | BALLOT, BASE & ~VK_SHADER_STAGE_FRAGMENT_BIT,   WAVE,        NONE},
        {"missing RT stage",   32,  32, BASIC | BALLOT, ALL & ~VK_SHADER_STAGE_ANY_HIT_BIT_KHR, WAVE | RT,   NONE},
        {"missing mesh stage", 32,  32, BASIC | BALLOT, ALL & ~VK_SHADER_STAGE_TASK_BIT_EXT,    WAVE | MESH, NONE},
    };
    struct d3d12_device device = {0};
    unsigned int i, j;

    device.vendor_hacks.nv_shader.initialized = initialized;
    for (i = 0; i < ARRAY_SIZE(profiles); i++)
    {
        device.d3d12_caps.options1.WaveOps = !!(profiles[i].d3d_caps & WAVE);
        device.d3d12_caps.options1.WaveLaneCountMin = profiles[i].min_lanes;
        device.d3d12_caps.options1.WaveLaneCountMax = profiles[i].max_lanes;
        device.d3d12_caps.options5.RaytracingTier = (profiles[i].d3d_caps & RT)
                ? D3D12_RAYTRACING_TIER_1_0 : D3D12_RAYTRACING_TIER_NOT_SUPPORTED;
        device.d3d12_caps.options7.MeshShaderTier = (profiles[i].d3d_caps & MESH)
                ? D3D12_MESH_SHADER_TIER_1 : D3D12_MESH_SHADER_TIER_NOT_SUPPORTED;
        device.device_info.vulkan_1_1_properties.subgroupSupportedOperations = profiles[i].ops;
        device.device_info.vulkan_1_1_properties.subgroupSupportedStages = profiles[i].stages;

        check_opcode(&device, NV_EXTN_OP_GET_LANE_ID, initialized && profiles[i].expected != NONE,
                profiles[i].name, profiles[i].ops);
        for (j = 0; j < ARRAY_SIZE(vote_opcodes); j++)
            check_opcode(&device, vote_opcodes[j], initialized && profiles[i].expected == LANE_AND_VOTES,
                    profiles[i].name, profiles[i].ops);
    }
}
"""

MAIN = r"""
static void test_global_timer(bool initialized)
{
    enum { EXTENSION = 1, DEVICE = 2, SUBGROUP = 4 };
    struct d3d12_device device = {0};
    unsigned int flags;

    device.vendor_hacks.nv_shader.initialized = initialized;
    for (flags = 0; flags <= (EXTENSION | DEVICE | SUBGROUP); ++flags)
    {
        device.vk_info.KHR_shader_clock = !!(flags & EXTENSION);
        device.device_info.shader_clock.shaderDeviceClock = !!(flags & DEVICE);
        device.device_info.shader_clock.shaderSubgroupClock = !!(flags & SUBGROUP);
        check_opcode(&device, NV_EXTN_OP_GET_SPECIAL, initialized && (flags & EXTENSION) && (flags & DEVICE),
                "global timer", flags);
    }
}

int main(void)
{
    static const D3D12_RAYTRACING_TIER tiers[] =
    {
        D3D12_RAYTRACING_TIER_NOT_SUPPORTED, D3D12_RAYTRACING_TIER_1_0,
        D3D12_RAYTRACING_TIER_1_1, D3D12_RAYTRACING_TIER_1_2,
    };
    unsigned int initialized, has_as, i;

    for (initialized = 0; initialized < 2; initialized++)
    {
        test_warp(initialized);
        test_global_timer(initialized);
        for (i = 0; i < ARRAY_SIZE(tiers); i++)
            for (has_as = 0; has_as < 2; has_as++)
                test_raytracing(initialized, tiers[i], has_as);
    }
    printf("NVAPI shader opcodes: %u checks passed\n", checks);
    return 0;
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=ROOT / "libs/vkd3d/device_vkd3d_ext.c")
    parser.add_argument("--test-source", type=Path, help="Use the ray-tracing cases from another d3d12_raytracing.c")
    parser.add_argument("--generate", type=Path)
    parser.add_argument("--build-dir", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    harness = generate(args.source.read_text(), args.test_source)
    if args.generate:
        args.generate.write_text(harness)
        return
    output = args.build_dir or Path(tempfile.mkdtemp(prefix="vkd3d-nv-shader-opcodes-"))
    output.mkdir(parents=True, exist_ok=True)
    generated, binary = output / "nv_shader_opcodes.c", output / "nv_shader_opcodes"
    generated.write_text(harness)
    flags = ["-std=c11", "-O2", "-g", "-UNDEBUG", "-Wall", "-Wextra", "-Werror"]
    if args.sanitize:
        flags += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-fno-pie", "-no-pie"]
    subprocess.run(shlex.split(os.environ.get("CC", "cc")) + flags +
                   shlex.split(os.environ.get("CFLAGS", "")) +
                   ["-I" + str(ROOT / "khronos/Vulkan-Headers/include"),
                    "-I" + str(ROOT / "include/private"), str(generated), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True, timeout=15)


if __name__ == "__main__":
    main()
