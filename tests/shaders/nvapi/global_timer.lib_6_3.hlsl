#define NV_SHADER_EXTN_SLOT u127
#define NV_SHADER_EXTN_REGISTER_SPACE space0
#include "../../../subprojects/dxil-spirv/shaders/nvapi/nvHLSLExtns.h"

RWStructuredBuffer<uint> output : register(u0);

[shader("raygeneration")]
void OcclusionRGS()
{
    output[0] = NvGetSpecial(NV_SPECIALOP_GLOBAL_TIMER_LO);
    output[1] = NvGetSpecial(NV_SPECIALOP_GLOBAL_TIMER_HI);
    output[2] = 0x1234abcd;
}
