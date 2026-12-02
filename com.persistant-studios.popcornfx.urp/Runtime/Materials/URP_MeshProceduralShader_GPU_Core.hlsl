//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------

#ifndef PKFX_URP_GPU_MESH_CORE_INCLUDED
#define PKFX_URP_GPU_MESH_CORE_INCLUDED

#include "Packages/com.unity.render-pipelines.universal/ShaderLibrary/Core.hlsl"
#include "Packages/com.unity.render-pipelines.core/ShaderLibrary/Common.hlsl"

#if defined(PK_HAS_TRANSFORM_UVS_ON) && !defined(PK_HAS_TRANSFORM_UVS)
	#define PK_HAS_TRANSFORM_UVS
#endif
#if defined(PK_HAS_ALPHA_REMAP_ON) && !defined(PK_HAS_ALPHA_REMAP)
	#define PK_HAS_ALPHA_REMAP
#endif

//----------------------------------------------------------------------------
// SOA buffer + per-semantic field offsets (in bytes, -1 = absent).
//----------------------------------------------------------------------------

ByteAddressBuffer	_PKFxParticleSOA;

struct SPKFxSlot
{
	int _ParticleStrideBytes;
	int _PositionOffset;
	int _SizeOffset;				// billboard only
	int _Size2Offset;				// billboard only
	int _RotationOffset;			// billboard only
	int _AxisOffset;				// billboard only
	int _Axis1Offset;				// billboard only
	int _ColorOffset;
	int _EmissiveOffset;
	int _AlphaCursorOffset;
	int _TextureIdOffset;
	int _UVScaleOffset;				// float2 per particle (TransformUVs)
	int _UVOffsetOffset;			// float2 per particle (TransformUVs)
	int _UVRotateOffset;			// float  per particle, radians (TransformUVs)
	int _ScaleOffset;				// float or float3 per particle
	int _OrientationOffset;			// quaternion per particle
	int _EnabledOffset;				// renderer Enabled pin, one u32 per particle
	int _Flags;						// PKFX_GPUFLAG_*
	int _ParticleCount;				// particles copied for the frame: the live count drawn never exceeds it
	int _Padding0;
};

// GPUStorageFlags::EGPUStorageFlags
#define PKFX_GPUFLAG_SCALE_FLOAT3		(1 << 0)
#define PKFX_GPUFLAG_EMISSIVE_FLOAT3	(1 << 1)

#include "UnityIndirect.cginc"

StructuredBuffer<SPKFxSlot>	_PKFxSlots;
float4						_NoColorStreamDefault;
int							_PKFxSlotCount;		// slot capacity: each submesh draws one command per slot

uint PKFxMesh_ResolveSlot()
{
	return GetCommandID(0) % (uint)max(_PKFxSlotCount, 1);
}

// Per-submesh import transform
float4x4	_PKFxMeshTransform;

float3 PKFxMesh_LoadFloat3(int offset, uint id)
{
	if (offset < 0) return (float3)0;
	return asfloat(_PKFxParticleSOA.Load3((uint)offset + id * 12u));
}

float2 PKFxMesh_LoadFloat2(int offset, uint id)
{
	if (offset < 0) return (float2)0;
	return asfloat(_PKFxParticleSOA.Load2((uint)offset + id * 8u));
}

float PKFxMesh_LoadFloat(int offset, uint id)
{
	if (offset < 0) return 0.0;
	return asfloat(_PKFxParticleSOA.Load((uint)offset + id * 4u));
}

float4 PKFxMesh_LoadFloat4(int offset, uint id)
{
	if (offset < 0) return float4(1, 1, 1, 1);
	return asfloat(_PKFxParticleSOA.Load4((uint)offset + id * 16u));
}

uint PKFxMesh_LoadUInt(int offset, uint id)
{
	if (offset < 0) return 0u;
	return _PKFxParticleSOA.Load((uint)offset + id * 4u);
}

float3 PKFxMesh_LoadEmissive(int offset, uint id, int flags)
{
	if (offset < 0) return (float3)0;
	if ((flags & PKFX_GPUFLAG_EMISSIVE_FLOAT3) != 0)
		return asfloat(_PKFxParticleSOA.Load3((uint)offset + id * 12u));
	return asfloat(_PKFxParticleSOA.Load4((uint)offset + id * 16u)).xyz;
}

//----------------------------------------------------------------------------

float4x4 PKFxMesh_ComposeTransform(float3 position, float4 quat, float3 scale)
{
	float	x = quat.x, y = quat.y, z = quat.z, w = quat.w;
	float3	axisX = float3(1.0 - 2.0 * (y * y + z * z),       2.0 * (x * y + z * w),       2.0 * (x * z - y * w)) * scale.x;
	float3	axisY = float3(      2.0 * (x * y - z * w), 1.0 - 2.0 * (x * x + z * z),       2.0 * (y * z + x * w)) * scale.y;
	float3	axisZ = float3(      2.0 * (x * z + y * w),       2.0 * (y * z - x * w), 1.0 - 2.0 * (x * x + y * y)) * scale.z;

	return float4x4(
		axisX.x, axisY.x, axisZ.x, position.x,
		axisX.y, axisY.y, axisZ.y, position.y,
		axisX.z, axisY.z, axisZ.z, position.z,
		0.0,     0.0,     0.0,     1.0);
}

//----------------------------------------------------------------------------

void PKFx_GPUMeshVertexImpl(float3 positionOS, float3 normalOS, uint instanceID,
	out float3 worldPos,
	out float3 worldNormal,
	out float4 outColor,
	out float4 outEmissive,				// .rgb = emissive, .w unused
	out float4 outTransformUVData,		// .xy = uv scale, .zw = uv offset
	out float  outTransformUVRotate,	// uv rotation in radians
	out float  outAlphaCursor,
	out float4 outOrientation)
{
	SPKFxSlot	slot = _PKFxSlots[PKFxMesh_ResolveSlot()];
	uint		localID = instanceID;

	[branch] if (localID >= (uint)slot._ParticleCount ||
				 (slot._EnabledOffset >= 0 && PKFxMesh_LoadUInt(slot._EnabledOffset, localID) == 0u))
	{
		// Every vertex on one point: the rasterizer drops the triangles, and no stream gets loaded
		worldPos = (float3)0;
		worldNormal = float3(0, 1, 0);
		outColor = (float4)0;
		outEmissive = (float4)0;
		outTransformUVData = (float4)0;
		outTransformUVRotate = 0.0;
		outAlphaCursor = 0.0;
		outOrientation = float4(0, 0, 0, 1);
		return;
	}

	float3 center	= PKFxMesh_LoadFloat3(slot._PositionOffset, localID);
	float4 quat		= (slot._OrientationOffset >= 0) ? PKFxMesh_LoadFloat4(slot._OrientationOffset, localID) : float4(0, 0, 0, 1);
	outOrientation	= quat;

	float3 scale;
	if (slot._ScaleOffset < 0)
		scale = float3(1, 1, 1);
	else if ((slot._Flags & PKFX_GPUFLAG_SCALE_FLOAT3) != 0)
		scale = PKFxMesh_LoadFloat3(slot._ScaleOffset, localID);
	else
		scale = PKFxMesh_LoadFloat(slot._ScaleOffset, localID).xxx;

	float4x4 instanceTr = PKFxMesh_ComposeTransform(center, quat, scale);
	
	float4 localPos	= mul(_PKFxMeshTransform, float4(positionOS, 1.0));
	worldPos		= mul(instanceTr, localPos).xyz;

	float3 localNrm	= mul((float3x3)_PKFxMeshTransform, normalOS);
	worldNormal		= normalize(mul((float3x3)instanceTr, localNrm));

	outColor	= (slot._ColorOffset >= 0) ? PKFxMesh_LoadFloat4(slot._ColorOffset, localID) : _NoColorStreamDefault;
	outEmissive	= float4(PKFxMesh_LoadEmissive(slot._EmissiveOffset, localID, slot._Flags), 0);

	outTransformUVData.xy	= (slot._UVScaleOffset  >= 0) ? PKFxMesh_LoadFloat2(slot._UVScaleOffset,  localID) : float2(1.0, 1.0);
	outTransformUVData.zw	= (slot._UVOffsetOffset >= 0) ? PKFxMesh_LoadFloat2(slot._UVOffsetOffset, localID) : float2(0.0, 0.0);
	outTransformUVRotate	= (slot._UVRotateOffset >= 0) ? PKFxMesh_LoadFloat(slot._UVRotateOffset, localID) : 0.0;
	outAlphaCursor			= (slot._AlphaCursorOffset >= 0) ? PKFxMesh_LoadFloat(slot._AlphaCursorOffset, localID) : 0.0;
}

//----------------------------------------------------------------------------

void PKFx_GPUMeshVertex(float3 positionOS, float3 normalOS, uint instanceID,
	out float3 worldPos,
	out float3 worldNormal,
	out float4 outColor,
	out float4 outEmissive,
	out float4 outTransformUVData,
	out float  outTransformUVRotate,
	out float  outAlphaCursor)
{
	float4	orientation;
	PKFx_GPUMeshVertexImpl(positionOS, normalOS, instanceID,
		worldPos, worldNormal, outColor, outEmissive,
		outTransformUVData, outTransformUVRotate, outAlphaCursor, orientation);
}

//----------------------------------------------------------------------------

// Lit variant
void PKFx_GPUMeshVertexLit(float3 positionOS, float3 normalOS, float4 tangentOS, uint instanceID,
	out float3 worldPos,
	out float3 worldNormal,
	out float4 worldTangent,			// .xyz = tangent, .w = bitangent sign
	out float4 outColor,
	out float4 outEmissive,
	out float4 outTransformUVData,
	out float  outTransformUVRotate,
	out float  outAlphaCursor)
{
	float4	quat;
	PKFx_GPUMeshVertexImpl(positionOS, normalOS, instanceID,
		worldPos, worldNormal, outColor, outEmissive,
		outTransformUVData, outTransformUVRotate, outAlphaCursor, quat);

	float4x4 rotationTr = PKFxMesh_ComposeTransform((float3)0, quat, float3(1, 1, 1));

	float3	localTgt = mul((float3x3)_PKFxMeshTransform, tangentOS.xyz);
	worldTangent = float4(mul((float3x3)rotationTr, localTgt), tangentOS.w);
}

//----------------------------------------------------------------------------

float2 PKFx_GPUMeshTransformUVs(float2 uv, float rotate, float4 scaleAndOffset, float2 rotationCenter)
{
#if defined(PK_HAS_TRANSFORM_UVS)
	float sR, cR;
	sincos(-rotate, sR, cR);
	float2x2 R = float2x2(cR, sR, -sR, cR);
	// Mesh UVs have V flipped relative to PopcornFX UVs: apply the PopcornFX transform in PopcornFX space
	float2 pkUV = float2(uv.x, 1.0 - uv.y);
	pkUV = mul((pkUV - rotationCenter) * scaleAndOffset.xy, R) + scaleAndOffset.zw + scaleAndOffset.xy * rotationCenter;
	return float2(pkUV.x, 1.0 - pkUV.y);
#else
	return uv;
#endif
}

#endif // PKFX_URP_GPU_MESH_CORE_INCLUDED
