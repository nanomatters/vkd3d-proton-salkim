#define NV_SHADER_EXTN_SLOT u127
#include "../../../subprojects/dxil-spirv/shaders/nvapi/nvHLSLExtns.h"

RWByteAddressBuffer output : register(u0);

[numthreads(128, 1, 1)]
void main(uint id : SV_GroupIndex)
{
    uint nativeLane = WaveGetLaneIndex();
    uint lane = NvGetLaneId();
    uint selected = (nativeLane & 32) ? 31 : 0;
    output.Store4(id * 48, uint4(nativeLane, lane, NvBallot(lane == selected), NvAny(lane == selected)));
    output.Store4(id * 48 + 16, uint4(NvAll(lane < 32), NvAll(lane != selected), NvAny(lane >= 32), NvBallot(1)));

    uint4 partial = uint4(0, 0, 0, 0xffffffff);
    [branch] if (lane & 1)
        partial = uint4(NvBallot(1), NvAll(lane & 1), NvAny(lane == 31), NvAny(!(lane & 1)));
    output.Store4(id * 48 + 32, partial);
}
