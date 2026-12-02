//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------

#ifndef PKFX_URP_GPU_PROCEDURAL_SG_INCLUDED
#define PKFX_URP_GPU_PROCEDURAL_SG_INCLUDED

#include "URP_ParticleProceduralShader_GPU_Core.hlsl"

void PKFx_GPUBillboard_float(
	float3 CornerOS,
	float InstanceID,
	out float3 WorldPos,
	out float4 Color,
	out float4 Emissive,
	out float4 UV,
	out float4 TransformUVData,
	out float2 TransformUVRotateFrameLerp,
	out float  AlphaCursor)
{
	PKFx_GPUBillboardVertex(CornerOS, (uint)InstanceID,
		WorldPos, Color, Emissive, UV,
		TransformUVData, TransformUVRotateFrameLerp, AlphaCursor);
}

void PKFx_TransformParticleUVs_float(
	in float2 UV, in float2 UV1, in float FrameLerp,
	in float Rotate, in float4 ScaleAndOffset, in float2 RotationCenter,
	out float2 UVOut, out float2 UV1Out,
	out float2 DUVdx, out float2 DUVdy,
	out float FrameLerpOut,
	out float2 OldUV0, out float2 OldUV1)
{
	PKFx_GPUTransformUVs(
		UV, UV1, FrameLerp, Rotate, ScaleAndOffset, RotationCenter,
		UVOut, UV1Out, OldUV0, OldUV1, DUVdx, DUVdy, FrameLerpOut);
}

#endif // PKFX_URP_GPU_PROCEDURAL_SG_INCLUDED
