//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------

// Core procedural billboarding for GPU-resident particle storage.
// No texture samplers here so this file can be safely included by ShaderGraph Custom Function Node
// Bound buffers and SPKFxSlot MUST mirror PKFxProceduralRendererGPU.SFieldOffsets.
//----------------------------------------------------------------------------

#ifndef PKFX_URP_GPU_PROCEDURAL_CORE_INCLUDED
#define PKFX_URP_GPU_PROCEDURAL_CORE_INCLUDED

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
	int _SizeOffset;
	int _Size2Offset;
	int _RotationOffset;
	int _AxisOffset;
	int _Axis1Offset;
	int _ColorOffset;
	int _EmissiveOffset;
	int _AlphaCursorOffset;
	int _TextureIdOffset;
	int _UVScaleOffset;				// float2 per particle (TransformUVs)
	int _UVOffsetOffset;			// float2 per particle (TransformUVs)
	int _UVRotateOffset;			// float  per particle, radians (TransformUVs)
	// Mesh-only slots: unused here, declared so this matches the shared struct.
	int _ScaleOffset;
	int _OrientationOffset;
	int _EnabledOffset;				// renderer Enabled pin, one u32 per particle
	int _Flags;						// PKFX_GPUFLAG_*
	int _ParticleCount;				// particles copied for the frame: the live count drawn never exceeds it
	int _Padding0;
};

#define PKFX_GPUFLAG_SCALE_FLOAT3		(1 << 0)
#define PKFX_GPUFLAG_EMISSIVE_FLOAT3	(1 << 1)

#include "UnityIndirect.cginc"

StructuredBuffer<SPKFxSlot>	_PKFxSlots;
int							_PKFxSlotCount;		// slot capacity: one RenderMeshIndirect command per slot

uint PKFx_ResolveSlot()
{
	return GetCommandID(0) % (uint)max(_PKFxSlotCount, 1);
}

float3 PKFx_LoadFloat3(int offset, uint id)
{
	if (offset < 0) return (float3)0;
	return asfloat(_PKFxParticleSOA.Load3((uint)offset + id * 12u));
}

float2 PKFx_LoadFloat2(int offset, uint id)
{
	if (offset < 0) return (float2)0;
	return asfloat(_PKFxParticleSOA.Load2((uint)offset + id * 8u));
}

float PKFx_LoadFloat(int offset, uint id)
{
	if (offset < 0) return 0.0;
	return asfloat(_PKFxParticleSOA.Load((uint)offset + id * 4u));
}

float4 PKFx_LoadFloat4(int offset, uint id)
{
	if (offset < 0) return float4(1, 1, 1, 1);
	return asfloat(_PKFxParticleSOA.Load4((uint)offset + id * 16u));
}

float3 PKFx_LoadEmissive(int offset, uint id, int flags)
{
	if (offset < 0) return (float3)0;
	if ((flags & PKFX_GPUFLAG_EMISSIVE_FLOAT3) != 0)
		return asfloat(_PKFxParticleSOA.Load3((uint)offset + id * 12u));
	return asfloat(_PKFxParticleSOA.Load4((uint)offset + id * 16u)).xyz;
}

// Atlas mode is a 3-state enum keyword:
//   PK_HAS_ATLAS_NONE
//   PK_HAS_ATLAS_BASIC
//   PK_HAS_ATLAS_WITH_BLEND
#if defined(PK_HAS_ATLAS_BASIC) || defined(PK_HAS_ATLAS_WITH_BLEND)
	// Bound by PKFxProceduralRendererGPU._BindToMaterial via kId_AtlasInfo. Each entry is a
	// float4 with (.xy = scale, .zw = offset) for one atlas cell.
	StructuredBuffer<float4>	_PKFxAtlasInfo;
	float						_AtlasCount;
#endif

StructuredBuffer<uint2>		_PKFxBillboardInfo;

// Matches EBillboardMode
// 0=ScreenAligned,
// 1=ViewposAligned,
// 2=AxisAligned,
// 3=AxisAlignedSpheroid,
// 4=AxisAlignedCapsule,
// 5=PlaneAligned
int		_BillboardMode;

#if defined(PK_HAS_ATLAS_BASIC) || defined(PK_HAS_ATLAS_WITH_BLEND)
float4 PKFx_LoadAtlasRect(uint texId)
{
	uint count = max((uint)_AtlasCount, 1u);
	uint clamped = min(texId, count - 1u);
	return _PKFxAtlasInfo[clamped];
}
#endif

//----------------------------------------------------------------------------
// Billboarding axes per mode.
//----------------------------------------------------------------------------

int PKFx_ResolveBillboardMode()
{
	uint flags = _PKFxBillboardInfo[0].x;
	if ((flags & 7u) == 0u)
		return _BillboardMode;
	return (int)((flags & 7u) - 1u);
}

void PKFx_ComputeBillboardAxes(int mode, float3 worldCenter, float3 axis0, float3 axis1, float2 size2, float rot, out float3 xAxis, out float3 yAxis, out float3 upVec, out float3 nAxis)
{
	float3 viewPos = _WorldSpaceCameraPos;
	float3 camToParticle = normalize(worldCenter - viewPos);

	// Quad normal before bending, per mode, mirroring the CPU billboarder's `nAxis`
	// (PKFxShaderCode/VertexBillboarding.cginc). Camera-facing modes all take -camToParticle;
	// ScreenAligned takes the camera's own backward axis and PlaneAligned the plane normal.
	nAxis = -camToParticle;

	const float NORMALIZER_EPSILON = 1e-8;
	const float3 SideVec  = float3(1, 0, 0);
	const float3 DepthVec = float3(0, 0,-1);

	upVec = float3(0, 0, 0); // only non-zero for AxisAlignedCapsule (mode 4)

	// `myCross(a,b) = cross(b,a)` matches the CPU SDK's left-handed billboarding helper.

	if (mode == 2)
	{
		// AxisAligned: y dimension = Axis0 magnitude (sprite stretches along velocity).
		float3 candidate = cross(axis0, camToParticle); // myCross(camToParticle, axis0)
		if (dot(candidate, candidate) > NORMALIZER_EPSILON)
			xAxis = normalize(candidate);
		else
		{
			float3 v = -SideVec * dot(camToParticle, DepthVec) + DepthVec * (dot(camToParticle, SideVec) + 0.01);
			xAxis = normalize(cross(v, camToParticle));
		}
		xAxis *= size2.x;
		yAxis  = axis0 * 0.5;
	}
	else if (mode == 3)
	{
		float3 candidate = cross(axis0, camToParticle);
		float3 sideVec;
		if (dot(candidate, candidate) > NORMALIZER_EPSILON)
			sideVec = normalize(candidate);
		else
		{
			float3 v = -SideVec * dot(camToParticle, DepthVec) + DepthVec * (dot(camToParticle, SideVec) + 0.01);
			sideVec = normalize(cross(v, camToParticle));
		}
		sideVec *= size2.x;
		float3 spheroidUp = cross(camToParticle, sideVec); // myCross(sideVec, camToParticle)
		xAxis = sideVec;
		yAxis = axis0 * 0.5 + spheroidUp;
	}
	else if (mode == 4)
	{
		float3 candidate = cross(axis0, camToParticle);
		float3 sideVec;
		if (dot(candidate, candidate) > NORMALIZER_EPSILON)
			sideVec = normalize(candidate);
		else
		{
			float3 v = -SideVec * dot(camToParticle, DepthVec) + DepthVec * (dot(camToParticle, SideVec) + 0.01);
			sideVec = normalize(cross(v, camToParticle));
		}
		sideVec *= size2.x * 1.41421356; // sqrt(2)
		xAxis = sideVec;
		yAxis = axis0 * 0.5;
		upVec = cross(camToParticle, sideVec); // myCross(sideVec, camToParticle)
		nAxis = normalize(cross(yAxis, sideVec)); // myCross(sideVec, yAxis)
	}
	else if (mode == 5)
	{
		float3 axisNrm = axis1;
		float3 axisFwd = axis0;
		float3 candidate = cross(axisFwd, axisNrm); // myCross(axisNrm, axisFwd)
		float3 sideVec;
		if (dot(candidate, candidate) > NORMALIZER_EPSILON)
			sideVec = normalize(candidate);
		else
		{
			float3 v = -SideVec * dot(axisNrm, DepthVec) + DepthVec * (dot(axisNrm, SideVec) + 0.01);
			sideVec = normalize(cross(axisNrm, v));
		}
		float3 planeUp = cross(axisNrm, sideVec); // myCross(sideVec, axisNrm)

		// In-plane rotation. Negated sine matches CPU `rotate_axis` (`s *= -1.f` in
		// PKFxShaderCode/VertexBillboarding.cginc:121): Unity/PKFx handedness fix.
		float cs, sn;
		sincos(-rot, sn, cs);
		float3 sRot = planeUp * sn + sideVec * cs;
		float3 uRot = planeUp * cs - sideVec * sn;
		sideVec = sRot;
		planeUp = uRot;

		xAxis = -sideVec * size2.x; // PlaneAligned flips X (per CPU)
		yAxis =  planeUp * size2.y;
		nAxis = axisNrm;
	}
	else if (mode == 1)
	{
		float3 upVector = cross(SideVec, DepthVec); // myCross(DepthVec, SideVec)
		float3 upAxisNudged = upVector + 0.01 * dot(upVector, camToParticle) * DepthVec;
		float3 sideWS = normalize(cross(upAxisNudged, camToParticle)); // myCross(camToParticle, upAxisNudged)
		float3 upWS   = cross(camToParticle, sideWS);                  // myCross(sideWS, camToParticle)
		float cs, sn;
		sincos(-rot, sn, cs); // Negated for Unity/PKFx handedness (see comment in mode 5).
		float3 sRot = upWS * sn + sideWS * cs;
		float3 uRot = upWS * cs - sideWS * sn;
		xAxis = sRot * size2.x;
		yAxis = uRot * size2.y;
	}
	else
	{
		// ScreenAligned (mode 0): use the camera's right/up axes (from inverse view = transpose V).
		float3 sideWS = float3(UNITY_MATRIX_V[0].x, UNITY_MATRIX_V[0].y, UNITY_MATRIX_V[0].z);
		float3 upWS   = float3(UNITY_MATRIX_V[1].x, UNITY_MATRIX_V[1].y, UNITY_MATRIX_V[1].z);
		nAxis = float3(UNITY_MATRIX_V[2].x, UNITY_MATRIX_V[2].y, UNITY_MATRIX_V[2].z);
		float cs, sn;
		sincos(-rot, sn, cs); // Negated for Unity/PKFx handedness (see comment in mode 5).
		float3 sRot = upWS * sn + sideWS * cs;
		float3 uRot = upWS * cs - sideWS * sn;
		xAxis = sRot * size2.x;
		yAxis = uRot * size2.y;
	}

	// Final yAxis flip:
	// Compensates for Unity's V=0-at-bottom texture loading convention versus the
	// V=0-at-top convention used by PKFx
	yAxis *= -1.0;
}

//----------------------------------------------------------------------------
// Shared vertex shading: consumes a corner offset in [-0.5,0.5]^3 and a
// particle instance ID, produces the world-space position and the data the
// fragment needs.
//----------------------------------------------------------------------------

void PKFx_GPUBillboardVertex(float3 corner, uint instanceID,
	out float3 worldPos,
	out float4 outColor,
	out float4 outEmissive,				// .rgb = emissive, .w = anim blend cursor (frac of frameLerp)
	out float4 outUV,					// .xy = atlas-mapped primary UV (UNTRANSFORMED), .zw = atlas-mapped blend UV
	out float4 outTransformUVData,		// .xy = uv scale, .zw = uv offset (TransformUVs, fragment-stage consumer)
	out float2 outTransformUVRotateFrameLerp,	// .x = uv rotation (radians), .y = frameLerp (integer = atlas slot, frac = blend cursor)
	out float  outAlphaCursor			// AlphaRemap.Cursor stream : V coord into the alpha-remap LUT
#if defined(PK_HAS_LIGHTING)
	, out float3 outNormalWS
	, out float4 outTangentWS			// .w = bitangent sign
#endif
	)
{
	SPKFxSlot	slot = _PKFxSlots[PKFx_ResolveSlot()];
	uint		localID = instanceID;

	[branch] if (localID >= (uint)slot._ParticleCount ||
				 (slot._EnabledOffset >= 0 && _PKFxParticleSOA.Load((uint)slot._EnabledOffset + localID * 4u) == 0u))
	{
		// Every corner on one point: the rasterizer drops the triangles, and no stream gets loaded
		worldPos = (float3)0;
		outColor = (float4)0;
		outEmissive = (float4)0;
		outUV = (float4)0;
		outTransformUVData = (float4)0;
		outTransformUVRotateFrameLerp = (float2)0;
		outAlphaCursor = 0.0;
#if defined(PK_HAS_LIGHTING)
		outNormalWS = float3(0, 0, 1);
		outTangentWS = float4(1, 0, 0, 1);
#endif
		return;
	}

	float3 worldCenter	= PKFx_LoadFloat3(slot._PositionOffset, localID);
	float3 axis0		= PKFx_LoadFloat3(slot._AxisOffset, localID);
	if (slot._AxisOffset < 0) axis0 = float3(0, 1, 0);
	float3 axis1		= PKFx_LoadFloat3(slot._Axis1Offset, localID);
	if (slot._Axis1Offset < 0) axis1 = float3(0, 0, 1);

	float2 size2;
#if defined(BB_SizeFloat2)
	size2 = (slot._Size2Offset >= 0) ? PKFx_LoadFloat2(slot._Size2Offset, localID) : float2(0.05, 0.05);
#else
	float s = (slot._SizeOffset >= 0) ? PKFx_LoadFloat(slot._SizeOffset, localID) : 0.05;
	size2 = float2(s, s);
#endif

	float rot	= PKFx_LoadFloat(slot._RotationOffset, localID);
	float4 col	= (slot._ColorOffset >= 0) ? PKFx_LoadFloat4(slot._ColorOffset, localID) : float4(1, 1, 1, 1);
	float3 emi	= PKFx_LoadEmissive(slot._EmissiveOffset, localID, slot._Flags);

	int mode = PKFx_ResolveBillboardMode();

	float3 xAxis;
	float3 yAxis;
	float3 upVec;
	float3 nAxis;
	PKFx_ComputeBillboardAxes(mode, worldCenter, axis0, axis1, size2, rot, xAxis, yAxis, upVec, nAxis);

	worldPos = worldCenter + 2.0 * (corner.x * xAxis + corner.y * yAxis) + corner.z * upVec;

#if defined(PK_HAS_LIGHTING)
	{
		// Normal bending
		float	nFactor = asfloat(_PKFxBillboardInfo[0].y);
		float	nw = 1.0 - nFactor;
		float3	xNrm = normalize(xAxis);
		float3	yNrm = normalize(yAxis);
		float	rlen = rsqrt(nw * nw + 2.0 * nFactor * nFactor);

		outNormalWS = (nAxis * nw + (xNrm * (corner.x * 2.0) + yNrm * (corner.y * 2.0)) * nFactor) * rlen;
		outTangentWS = float4(xNrm, 1.0);
	}
#endif

	outColor = col;
	outEmissive = float4(emi, 0);

	float2 uv = corner.xy + 0.5;

#if defined(PK_HAS_ROTATE_UVS)
	{
		float cs;
		float sn;
		sincos(rot, sn, cs);
		float2 c = uv - 0.5;
		uv = float2(c.x * cs - c.y * sn, c.x * sn + c.y * cs) + 0.5;
	}
#endif

	float idf = (slot._TextureIdOffset >= 0)
		? abs(asfloat(_PKFxParticleSOA.Load((uint)slot._TextureIdOffset + localID * 4u)))
		: 0.0;

#if defined(PK_HAS_ATLAS_BASIC) || defined(PK_HAS_ATLAS_WITH_BLEND)
	uint texId0 = (uint)floor(idf);
	uint texId1 = texId0;
	float blend = 0.0;
	#if defined(PK_HAS_ATLAS_WITH_BLEND)
		texId1 = texId0 + 1u;
		blend = frac(idf);
	#endif
	float4 rect0 = PKFx_LoadAtlasRect(texId0);
	float4 rect1 = PKFx_LoadAtlasRect(texId1);
	outUV.xy = uv * rect0.xy + rect0.zw;
	outUV.zw = uv * rect1.xy + rect1.zw;
	outEmissive.w = blend;
#else
	outUV.xy = uv;
	outUV.zw = uv;
#endif

	outTransformUVData.xy	= (slot._UVScaleOffset  >= 0) ? PKFx_LoadFloat2(slot._UVScaleOffset,  localID) : float2(1.0, 1.0);
	outTransformUVData.zw	= (slot._UVOffsetOffset >= 0) ? PKFx_LoadFloat2(slot._UVOffsetOffset, localID) : float2(0.0, 0.0);
	outTransformUVRotateFrameLerp.x = (slot._UVRotateOffset >= 0) ? PKFx_LoadFloat(slot._UVRotateOffset, localID) : 0.0;
	outTransformUVRotateFrameLerp.y = idf;

	outAlphaCursor = (slot._AlphaCursorOffset >= 0) ? PKFx_LoadFloat(slot._AlphaCursorOffset, localID) : 0.0;
}

//----------------------------------------------------------------------------

// Billboard UVs have V pointing down the image, as on the CPU path (SampleParticleTexture flipV)
float2 PKFx_GPUBillboardTexCoord(float2 uv)
{
	return float2(uv.x, 1.0 - uv.y);
}

//----------------------------------------------------------------------------

void PKFx_GPUTransformUVs(
	float2 uv0, float2 uv1, float frameLerp,
	float rotate, float4 scaleAndOffset, float2 rotationCenter,
	out float2 uv0Out, out float2 uv1Out,
	out float2 oldUV0, out float2 oldUV1,
	out float2 dUVdx, out float2 dUVdy,
	out float frameLerpOut)
{
	oldUV0 = uv0;
	oldUV1 = uv1;
	uv0Out = uv0;
	uv1Out = uv1;
	dUVdx = float2(0.0, 0.0);
	dUVdy = float2(0.0, 0.0);
	frameLerpOut = frac(frameLerp);

#if defined(PK_HAS_TRANSFORM_UVS)
	float sR, cR;
	sincos(-rotate, sR, cR);
	float2x2 R = float2x2(cR, sR, -sR, cR);
	float2 scale = scaleAndOffset.xy;
	float2 offset = scaleAndOffset.zw + scale * rotationCenter;

	#if defined(PK_HAS_ATLAS_BASIC) || defined(PK_HAS_ATLAS_WITH_BLEND)
		uint texId0 = (uint)floor(abs(frameLerp));
		float4 rect0 = PKFx_LoadAtlasRect(texId0);
		float2 n0 = (uv0 - rect0.zw) / rect0.xy;
		n0 = mul((n0 - rotationCenter) * scale, R) + offset;
		float2 _uv0 = n0 * rect0.xy + rect0.zw;
		dUVdx = ddx(_uv0);
		dUVdy = ddy(_uv0);
		uv0Out = frac(n0) * rect0.xy + rect0.zw;
		#if defined(PK_HAS_ATLAS_WITH_BLEND)
			uint texId1 = texId0 + 1u;
			float4 rect1 = PKFx_LoadAtlasRect(texId1);
			float2 n1 = (uv1 - rect1.zw) / rect1.xy;
			n1 = mul((n1 - rotationCenter) * scale, R) + offset;
			uv1Out = frac(n1) * rect1.xy + rect1.zw;
		#endif
	#else
		float2 n = mul((uv0 - rotationCenter) * scale, R) + offset;
		dUVdx = ddx(n);
		dUVdy = ddy(n);
		uv0Out = frac(n);
		uv1Out = uv0Out;
	#endif
#endif
}


void PKFx_GPUTransformUVs_float(
	float2 uv0, float2 uv1, float frameLerp,
	float rotate, float4 scaleAndOffset, float2 rotationCenter,
	out float2 uv0Out, out float2 uv1Out,
	out float2 oldUV0, out float2 oldUV1,
	out float2 dUVdx, out float2 dUVdy,
	out float frameLerpOut)
{
    PKFx_GPUTransformUVs(
	uv0, uv1, frameLerp,
	rotate, scaleAndOffset, rotationCenter,
	uv0Out, uv1Out,
	oldUV0, oldUV1,
	dUVdx, dUVdy,
	frameLerpOut);
}

#endif // PKFX_URP_GPU_PROCEDURAL_CORE_INCLUDED
