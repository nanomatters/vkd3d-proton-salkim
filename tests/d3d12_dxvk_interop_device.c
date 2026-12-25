
/*
 * Salkim modifications by Erhan Bilgili on 2026-11-30, 2026-12-02, 2026-12-03 and 2026-12-25.
 *
 * Copyright 2024 NVIDIA Corporation
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#define VKD3D_DBG_CHANNEL VKD3D_DBG_CHANNEL_API
#include "d3d12_crosstest.h"
#include "vkd3d_command_queue_vkd3d_ext.h"
#include "nvShaderExtnEnums.h"
#include "vkd3d_nv_shader.h"

void test_vkd3d_dxvk_cmdbuf_interop(void)
{
    PFN_vkCmdUpdateBuffer pfn_vkCmdUpdateBuffer;
    ID3D12DXVKInteropDevice1 *interop_device;
    ID3D12GraphicsCommandList *command_list;
    ID3D12CommandAllocator *allocator;
    VkPhysicalDevice vkPhysicalDevice;
    struct resource_readback rb;
    struct test_context context;
    ID3D12CommandQueue *queue;
    VkCommandBuffer vkCmdBuf;
    ID3D12Resource *buffer;
    ID3D12Device *device;
    VkInstance vkInstance;
    unsigned int value;
    VkDevice vkDevice;
    VkFormat format;
    UINT64 vkBuffer;
    UINT64 offset;
    HRESULT hr;

    static const unsigned int data_values[] = {0xdeadbeef, 0xf00baa, 0xdeadbeef, 0xf00baa};
    static const uint32_t update_data[3] = { 0x1020304, 0xc0d0e0f, 0x5060708};

    // Initialize pointer to GDPA function
    if (!init_vulkan_loader())
        return;

    if (!init_test_context(&context, NULL))
        return;

    device = context.device;

    if (FAILED(hr = ID3D12Device_QueryInterface(device,
            &IID_ID3D12DXVKInteropDevice1, (void **)&interop_device)))
    {
        skip("ID3D12DXVKInteropDevice1 not implemented.\n");
        destroy_test_context(&context);
        return;
    }

    if (FAILED(hr = ID3D12DXVKInteropDevice1_GetVulkanHandles(interop_device,
        &vkInstance,
        &vkPhysicalDevice,
        &vkDevice)))
    {
        ok(hr == S_OK, "ID3D12DXVKInteropDevice1_GetVulkanHandles failed %#x.\n", (int)hr);
        destroy_test_context(&context);
        return;
    }

    pfn_vkCmdUpdateBuffer = (PFN_vkCmdUpdateBuffer)pfn_vkGetDeviceProcAddr(vkDevice, "vkCmdUpdateBuffer");
    if (!pfn_vkCmdUpdateBuffer)
    {
        ok(pfn_vkCmdUpdateBuffer, "vkCmdUpdateBuffer not found.\n");
        destroy_test_context(&context);
        return;
    }

    if (FAILED(hr = ID3D12DXVKInteropDevice1_CreateInteropCommandAllocator(interop_device,
        D3D12_COMMAND_LIST_TYPE_DIRECT,
        VK_QUEUE_FAMILY_IGNORED,
        &allocator)))
    {
        ok(hr == S_OK, "ID3D12DXVKInteropDevice1_CreateInteropCommandAllocator failed %#x.\n", (int)hr);
        destroy_test_context(&context);
        return;
    }

    if (FAILED(hr = ID3D12Device_CreateCommandList(device, 0, D3D12_COMMAND_LIST_TYPE_DIRECT,
            allocator, NULL, &IID_ID3D12GraphicsCommandList, (void **)&command_list)))
    {
        ok(hr == S_OK, "ID3D12Device_CreateCommandList failed %#x.\n", (int)hr);
        destroy_test_context(&context);
        return;
    }

    if (FAILED(hr = ID3D12DXVKInteropDevice1_BeginVkCommandBufferInterop(interop_device,
        (ID3D12CommandList*)command_list,
        &vkCmdBuf)))
    {
        ok(hr == S_OK, "ID3D12DXVKInteropDevice1_BeginVulkanCmdHandles failed %#x.\n", (int)hr);
        destroy_test_context(&context);
        return;
    }

    queue = context.queue;

    // Create a D3D12 Buffer
    buffer = create_default_buffer(device,
                sizeof(data_values),
                D3D12_RESOURCE_FLAG_NONE,
                D3D12_RESOURCE_STATE_COPY_DEST);
    upload_buffer_data(buffer, 0, sizeof(data_values), data_values, queue, command_list);
    reset_command_list(command_list, allocator);


    // Export it to VK and use VK functions to manipulate it
    ID3D12DXVKInteropDevice1_GetVulkanResourceInfo1(interop_device,
        buffer,
        &vkBuffer,
        &offset,
        &format);

    // Update in the pattern 0 1 - 2
    pfn_vkCmdUpdateBuffer(vkCmdBuf, (VkBuffer)vkBuffer, 0, sizeof(data_values[0]) * 2, &update_data[0]);
    pfn_vkCmdUpdateBuffer(vkCmdBuf, (VkBuffer)vkBuffer, sizeof(data_values[0]) * 3, sizeof(data_values[0]), &update_data[2]);

    if (FAILED(hr = ID3D12DXVKInteropDevice1_EndVkCommandBufferInterop(interop_device,
        (ID3D12CommandList*)command_list)))
    {
        ok(hr == S_OK, "ID3D12DXVKInteropDevice1_EndVulkanCmdHandles failed %#x.\n", (int)hr);
        destroy_test_context(&context);
        return;
    }

    // Back to D3D12 logic, close the command list + execute it
    hr = ID3D12GraphicsCommandList_Close(command_list);
    ok(hr == S_OK, "Got unexpected hr %#x.\n", (int)hr);
    exec_command_list(queue, command_list);
    wait_queue_idle(device, queue);
    reset_command_list(command_list, allocator);


    // Validate data
    get_buffer_readback_with_command_list(buffer, DXGI_FORMAT_R32_UINT, &rb, queue, command_list);
    value = get_readback_uint(&rb, 0, 0, 0);
    ok(value == update_data[0], "Got unexpected value %#x, expected %#x.\n", value, update_data[0]);
    value = get_readback_uint(&rb, 1, 0, 0);
    ok(value == update_data[1], "Got unexpected value %#x, expected %#x.\n", value, update_data[1]);
    value = get_readback_uint(&rb, 2, 0, 0);
    ok(value == data_values[2], "Got unexpected value %#x, expected %#x.\n", value, data_values[2]);
    value = get_readback_uint(&rb, 3, 0, 0);
    ok(value == update_data[2], "Got unexpected value %#x, expected %#x.\n", value, update_data[2]);
    release_resource_readback(&rb);
    reset_command_list(command_list, allocator);

    ID3D12Resource_Release(buffer);
    ID3D12GraphicsCommandList_Release(command_list);
    ID3D12CommandAllocator_Release(allocator);
    ID3D12DXVKInteropDevice1_Release(interop_device);
    destroy_test_context(&context);
}

void test_cpu_visible_vidmem_heap(void)
{
    static const UINT64 sizes[] = {64 * 1024, 4 * 1024 * 1024};
    D3D12_FEATURE_DATA_D3D12_OPTIONS16 options = {0};
    D3D12_HEAP_PROPERTIES properties[2] = {{0}};
    D3D12_HEAP_DESC desc = {0}, actual;
    ID3D12DXVKInteropDevice4 *interop;
    struct test_context context;
    ID3D12Heap *heap;
    UINT64 memory, offset;
    UINT32 types[ARRAY_SIZE(properties)];
    unsigned int i, j;
    HRESULT hr;

    if (!init_test_context(&context, NULL))
        return;

    if (FAILED(ID3D12Device_QueryInterface(context.device, &IID_ID3D12DXVKInteropDevice4, (void **)&interop)))
    {
        skip("CPU-visible video memory hint is unavailable.\n");
        destroy_test_context(&context);
        return;
    }

    ID3D12Device_CheckFeatureSupport(context.device, D3D12_FEATURE_D3D12_OPTIONS16, &options, sizeof(options));
    properties[0].Type = D3D12_HEAP_TYPE_UPLOAD;
    properties[0].CreationNodeMask = properties[0].VisibleNodeMask = 1;
    properties[1] = ID3D12Device_GetCustomHeapProperties(context.device, 1, D3D12_HEAP_TYPE_UPLOAD);
    desc.Alignment = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    desc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    for (i = 0; i < ARRAY_SIZE(sizes); ++i)
    {
        desc.SizeInBytes = sizes[i];
        for (j = 0; j < ARRAY_SIZE(properties); ++j)
        {
            types[j] = ~0u;
            desc.Properties = properties[j];
            hr = ID3D12DXVKInteropDevice4_CreateCpuVisibleVidmemHeap(interop, &desc, &IID_ID3D12Heap, (void **)&heap);
            ok(hr == S_OK, "Heap %u, type %u, hr %#x.\n", i, j, (int)hr);
            if (FAILED(hr))
                continue;

            actual = ID3D12Heap_GetDesc(heap);
            ok(!memcmp(&actual.Properties, &properties[j], sizeof(actual.Properties)) &&
                    actual.SizeInBytes == sizes[i] && actual.Flags == desc.Flags,
                    "Heap %u, type %u changed its description.\n", i, j);

            hr = ID3D12DXVKInteropDevice4_GetVulkanHeapInfo(interop, heap, &memory, &offset, &types[j]);
            ok(hr == S_OK, "Heap %u, type %u, GetVulkanHeapInfo failed, hr %#x.\n", i, j, (int)hr);
            ID3D12Heap_Release(heap);
        }

        if (options.GPUUploadHeapSupported && properties[1].CPUPageProperty == D3D12_CPU_PAGE_PROPERTY_WRITE_COMBINE)
            ok(types[0] == types[1], "Heap %u uses memory type %u for UPLOAD and %u for CUSTOM.\n",
                    i, types[0], types[1]);
    }

    hr = ID3D12DXVKInteropDevice4_CreateCpuVisibleVidmemHeap(interop, NULL, &IID_ID3D12Heap, (void **)&heap);
    ok(hr == E_INVALIDARG && !heap, "Invalid description, hr %#x.\n", (int)hr);
    ID3D12DXVKInteropDevice4_Release(interop);
    destroy_test_context(&context);
}

void test_vkd3d_out_of_band_interop(void)
{
    /* Just verify that it doesn't explode. */
    D3D12_COMMAND_QUEUE_DESC queue_desc;
    ID3D12CommandQueueExt *queue_ext;
    ID3D12CommandQueue *queues[2];
    struct test_context context;
    unsigned int i;

    if (!init_compute_test_context(&context))
        return;

    memset(&queue_desc, 0, sizeof(queue_desc));
    queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    for (i = 0; i < ARRAY_SIZE(queues); i++)
        ID3D12Device_CreateCommandQueue(context.device, &queue_desc, &IID_ID3D12CommandQueue, (void**)&queues[i]);

    for (i = 0; i < ARRAY_SIZE(queues); i++)
    {
        if (SUCCEEDED(ID3D12CommandQueue_QueryInterface(queues[i], &IID_ID3D12CommandQueueExt, (void **)&queue_ext)))
        {
            ID3D12CommandQueueExt_NotifyOutOfBandCommandQueue(queue_ext, D3D12_OUT_OF_BAND_CQ_TYPE_PRESENT);
            ID3D12CommandQueueExt_Release(queue_ext);
        }
    }

    for (i = 0; i < ARRAY_SIZE(queues); i++)
        ID3D12CommandQueue_Release(queues[i]);

    destroy_test_context(&context);
}

void test_nvapi_compute_pipeline_slot(void)
{
#include "shaders/pso/headers/cs_create_pso.h"
    const D3D12_ROOT_SIGNATURE_DESC root_desc = {0};
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {0};
    ID3D12NvShaderPipelineDevice *pipeline_device;
    ID3D12PipelineState *state = NULL;
    struct test_context context;
    ID3D12DeviceExt4 *ext;
    ID3DBlob *blob = NULL;
    HRESULT hr;

    if (!init_compute_test_context(&context))
        return;
    if (FAILED(ID3D12Device_QueryInterface(context.device, &IID_ID3D12NvShaderPipelineDevice, (void **)&pipeline_device)))
    {
        skip("Per-pipeline NVAPI shader slots are unavailable.\n");
        destroy_test_context(&context);
        return;
    }
    hr = ID3D12Device_QueryInterface(context.device, &IID_ID3D12DeviceExt4, (void **)&ext);
    ok(hr == S_OK, "Failed to get device extension, hr %#x.\n", (int)hr);
    if (FAILED(hr))
        goto done;

    create_root_signature(context.device, &root_desc, &context.root_signature);
    desc.pRootSignature = context.root_signature;
    desc.CS = cs_create_pso_dxbc;
    ID3D12DeviceExt4_SetNvShaderExtnSlotSpace(ext, 12, 1, FALSE);
    ID3D12DeviceExt4_SetNvShaderExtnSlotSpace(ext, 13, 1, TRUE);

    hr = ID3D12NvShaderPipelineDevice_CreateComputePipelineStateWithSlot(pipeline_device, &desc, 12, 1, &state);
    ok(hr == S_OK, "Failed to create pipeline with explicit slot, hr %#x.\n", (int)hr);
    if (FAILED(hr))
        goto release_ext;
    hr = ID3D12PipelineState_GetCachedBlob(state, &blob);
    ID3D12PipelineState_Release(state);
    ok(hr == S_OK, "Failed to get cached pipeline, hr %#x.\n", (int)hr);
    if (FAILED(hr))
        goto release_ext;

    desc.CachedPSO.pCachedBlob = ID3D10Blob_GetBufferPointer(blob);
    desc.CachedPSO.CachedBlobSizeInBytes = ID3D10Blob_GetBufferSize(blob);

    hr = ID3D12NvShaderPipelineDevice_CreateComputePipelineStateWithSlot(pipeline_device, &desc, 12, 2, &state);
    ok(hr == E_INVALIDARG, "Cache accepted a different register space, hr %#x.\n", (int)hr);
    if (SUCCEEDED(hr))
        ID3D12PipelineState_Release(state);
    hr = ID3D12Device_CreateComputePipelineState(context.device, &desc, &IID_ID3D12PipelineState, (void **)&state);
    ok(hr == E_INVALIDARG, "Cache accepted the thread's different slot, hr %#x.\n", (int)hr);
    if (SUCCEEDED(hr))
        ID3D12PipelineState_Release(state);

    ID3D12DeviceExt4_SetNvShaderExtnSlotSpace(ext, UINT32_MAX, 0, TRUE);
    hr = ID3D12Device_CreateComputePipelineState(context.device, &desc, &IID_ID3D12PipelineState, (void **)&context.pipeline_state);
    ok(hr == S_OK, "Global and explicit slots should match, hr %#x.\n", (int)hr);
    ID3D10Blob_Release(blob);

release_ext:
    ID3D12DeviceExt4_Release(ext);
done:
    ID3D12NvShaderPipelineDevice_Release(pipeline_device);
    destroy_test_context(&context);
}

static void run_nvapi_warp_votes(bool pipeline_slot, bool warp_only)
{
#include "shaders/nvapi/headers/warp_votes.h"
    ID3D12NvShaderPipelineDevice1 *warp_device = NULL;
    D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc;
    D3D12_ROOT_SIGNATURE_DESC root_desc;
    D3D12_ROOT_PARAMETER root_parameter;
    struct resource_readback readback;
    struct test_context context;
    ID3D12Resource *output;
    ID3D12DeviceExt4 *ext;
    unsigned int i, j, max_lane = 0;
    HRESULT hr;

    if (!init_compute_test_context(&context))
        return;
    hr = ID3D12Device_QueryInterface(context.device, &IID_ID3D12DeviceExt4, (void **)&ext);
    if (FAILED(hr))
    {
        skip("NVAPI shader extensions are not supported.\n");
        destroy_test_context(&context);
        return;
    }
    if (!ID3D12DeviceExt4_IsNvShaderExtnOpCodeSupported(ext, NV_EXTN_OP_GET_LANE_ID) ||
            !ID3D12DeviceExt4_IsNvShaderExtnOpCodeSupported(ext, NV_EXTN_OP_VOTE_ALL) ||
            !ID3D12DeviceExt4_IsNvShaderExtnOpCodeSupported(ext, NV_EXTN_OP_VOTE_ANY) ||
            !ID3D12DeviceExt4_IsNvShaderExtnOpCodeSupported(ext, NV_EXTN_OP_VOTE_BALLOT))
    {
        skip("32-lane NVAPI warp operations are not supported.\n");
        ID3D12DeviceExt4_Release(ext);
        destroy_test_context(&context);
        return;
    }

    if (warp_only)
    {
        hr = ID3D12Device_QueryInterface(context.device, &IID_ID3D12NvShaderPipelineDevice1, (void **)&warp_device);
        ok(hr == S_OK, "Failed to get the warp shader slot interface, hr %#x.\n", (int)hr);
        if (FAILED(hr))
        {
            ID3D12DeviceExt4_Release(ext);
            destroy_test_context(&context);
            return;
        }
    }

    memset(&root_parameter, 0, sizeof(root_parameter));
    root_parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    root_parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    memset(&root_desc, 0, sizeof(root_desc));
    root_desc.NumParameters = 1;
    root_desc.pParameters = &root_parameter;
    create_root_signature(context.device, &root_desc, &context.root_signature);

    memset(&pipeline_desc, 0, sizeof(pipeline_desc));
    pipeline_desc.pRootSignature = context.root_signature;
    pipeline_desc.CS = warp_votes_dxil;
    if (pipeline_slot && warp_device)
        hr = ID3D12NvShaderPipelineDevice1_CreateComputePipelineStateWithWarpSlot(warp_device,
                &pipeline_desc, 127, 0, &context.pipeline_state);
    else if (pipeline_slot)
    {
        ID3D12NvShaderPipelineDevice *pipeline_device;

        hr = ID3D12Device_QueryInterface(context.device, &IID_ID3D12NvShaderPipelineDevice, (void **)&pipeline_device);
        if (FAILED(hr))
        {
            skip("Per-pipeline NVAPI shader slots are unavailable.\n");
            ID3D12DeviceExt4_Release(ext);
            destroy_test_context(&context);
            return;
        }
        hr = ID3D12NvShaderPipelineDevice_CreateComputePipelineStateWithSlot(pipeline_device,
                &pipeline_desc, 127, 0, &context.pipeline_state);
        ID3D12NvShaderPipelineDevice_Release(pipeline_device);
    }
    else
    {
        hr = warp_device ? ID3D12NvShaderPipelineDevice1_SetWarpShaderSlot(warp_device, 127, 0, FALSE)
                : ID3D12DeviceExt4_SetNvShaderExtnSlotSpace(ext, 127, 0, FALSE);
        ok(hr == S_OK, "Failed to set the extension slot, hr %#x.\n", (int)hr);
        hr = ID3D12Device_CreateComputePipelineState(context.device, &pipeline_desc,
                &IID_ID3D12PipelineState, (void **)&context.pipeline_state);
        ID3D12DeviceExt4_SetNvShaderExtnSlotSpace(ext, UINT32_MAX, 0, FALSE);
    }
    if (warp_device)
        ID3D12NvShaderPipelineDevice1_Release(warp_device);
    ok(hr == S_OK, "Failed to create the NVAPI pipeline, hr %#x.\n", (int)hr);
    if (FAILED(hr))
    {
        ID3D12DeviceExt4_Release(ext);
        destroy_test_context(&context);
        return;
    }

    output = create_default_buffer(context.device, 128 * 48, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    ID3D12GraphicsCommandList_SetComputeRootSignature(context.list, context.root_signature);
    ID3D12GraphicsCommandList_SetPipelineState(context.list, context.pipeline_state);
    ID3D12GraphicsCommandList_SetComputeRootUnorderedAccessView(context.list, 0,
            ID3D12Resource_GetGPUVirtualAddress(output));
    ID3D12GraphicsCommandList_Dispatch(context.list, 1, 1, 1);
    transition_resource_state(context.list, output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_COPY_SOURCE);
    get_buffer_readback_with_command_list(output, DXGI_FORMAT_R32_UINT,
            &readback, context.queue, context.list);

    for (i = 0; i < 128; i++)
    {
        unsigned int wave_lane = get_readback_uint(&readback, i * 12, 0, 0);
        unsigned int lane = wave_lane & 31, warp = wave_lane / 32;
        unsigned int mask = (warp & 1) ? 0x80000000u : 1;
        unsigned int expected[] =
        {
            lane, mask, UINT32_MAX, UINT32_MAX, 0, 0, UINT32_MAX,
            lane & 1 ? 0xaaaaaaaau : 0, lane & 1 ? UINT32_MAX : 0,
            lane & 1 ? UINT32_MAX : 0, lane & 1 ? 0 : UINT32_MAX,
        };
        if (wave_lane > max_lane)
            max_lane = wave_lane;
        for (j = 0; j < ARRAY_SIZE(expected); j++)
        {
            unsigned int actual = get_readback_uint(&readback, i * 12 + j + 1, 0, 0);
            ok(actual == expected[j], "Thread %u, native lane %u, operation %u: got %#x, expected %#x.\n",
                    i, wave_lane, j, actual, expected[j]);
        }
    }
    trace("Highest native wave lane in the dispatch: %u.\n", max_lane);
    release_resource_readback(&readback);
    ID3D12Resource_Release(output);
    ID3D12DeviceExt4_Release(ext);
    destroy_test_context(&context);
}

void test_nvapi_warp_votes(void)
{
    run_nvapi_warp_votes(false, false);
    run_nvapi_warp_votes(false, true);
}

void test_nvapi_compute_pipeline_slot_warp_votes(void)
{
    run_nvapi_warp_votes(true, false);
    run_nvapi_warp_votes(true, true);
}

void test_nvapi_warp_capabilities(void)
{
    static const struct
    {
        unsigned int min_size, max_size;
        bool supported;
    } widths[] =
    {
        {0, 32, false}, {16, 32, false}, {32, 32, true}, {32, 64, true},
        {64, 128, true}, {128, 128, true}, {48, 64, false}, {64, 32, false}, {32, 256, false},
    };
    VkPhysicalDeviceVulkan11Properties p = {0};
    unsigned int i;

    p.subgroupSupportedStages = VK_SHADER_STAGE_ALL_GRAPHICS | VK_SHADER_STAGE_COMPUTE_BIT;
    p.subgroupSupportedOperations = VK_SUBGROUP_FEATURE_BASIC_BIT | VK_SUBGROUP_FEATURE_BALLOT_BIT;
    for (i = 0; i < ARRAY_SIZE(widths); ++i)
        ok(vkd3d_nv_shader_supports_warp_op(&p, widths[i].min_size, widths[i].max_size, true, false, false)
                == widths[i].supported, "Unexpected warp support for %u..%u lanes.\n",
                widths[i].min_size, widths[i].max_size);

    ok(!vkd3d_nv_shader_supports_warp_op(&p, 32, 32, true, true, false), "Missing ray tracing stages.\n");
    ok(!vkd3d_nv_shader_supports_warp_op(&p, 32, 32, true, false, true), "Missing mesh stages.\n");
    p.subgroupSupportedOperations = VK_SUBGROUP_FEATURE_BASIC_BIT;
    ok(vkd3d_nv_shader_supports_warp_op(&p, 32, 32, false, false, false), "Lane ID only requires basic operations.\n");
    ok(!vkd3d_nv_shader_supports_warp_op(&p, 32, 32, true, false, false), "Votes require ballot operations.\n");
    p.subgroupSupportedStages &= ~VK_SHADER_STAGE_VERTEX_BIT;
    ok(!vkd3d_nv_shader_supports_warp_op(&p, 32, 32, false, false, false), "Missing vertex stage.\n");
    p.subgroupSupportedStages = VK_SHADER_STAGE_ALL;
    p.subgroupSupportedOperations = VK_SUBGROUP_FEATURE_BALLOT_BIT;
    ok(!vkd3d_nv_shader_supports_warp_op(&p, 32, 32, false, false, false), "Missing basic operations.\n");
    p.subgroupSupportedOperations |= VK_SUBGROUP_FEATURE_BASIC_BIT;
    ok(vkd3d_nv_shader_supports_warp_op(&p, 32, 32, true, true, true), "All required stages and operations.\n");
}
