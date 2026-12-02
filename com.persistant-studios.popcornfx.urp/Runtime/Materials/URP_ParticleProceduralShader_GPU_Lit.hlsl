//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------

#ifndef PKFX_URP_GPU_PROCEDURAL_LIT_INCLUDED
#define PKFX_URP_GPU_PROCEDURAL_LIT_INCLUDED

#ifndef PK_HAS_LIGHTING
	#define PK_HAS_LIGHTING 1
#endif

#include "URP_ParticleProceduralShader_GPU_Core.hlsl"
#include "URP_ProceduralShader_GPU_Lighting.hlsl"
#include "Packages/com.unity.render-pipelines.universal/ShaderLibrary/SurfaceInput.hlsl"

//----------------------------------------------------------------------------

TEXTURE2D(_MainTex);				SAMPLER(sampler_MainTex);
float4 _MainTex_ST;

#if defined(PK_HAS_ALPHA_REMAP)
	TEXTURE2D(_AlphaMap);			SAMPLER(sampler_AlphaMap);
#endif

#if defined(PK_HAS_DIFFUSE_RAMP)
	TEXTURE2D(_DiffuseRampMap);		SAMPLER(sampler_DiffuseRampMap);
#endif

#if defined(PK_HAS_EMISSIVE_BASIC) || defined(PK_HAS_EMISSIVE_WITH_RAMP)
	TEXTURE2D(_EmissiveMap);		SAMPLER(sampler_EmissiveMap);
#endif

#if defined(PK_HAS_EMISSIVE_WITH_RAMP)
	TEXTURE2D(_EmissiveRampMap);	SAMPLER(sampler_EmissiveRampMap);
#endif

float	_CutOutAlpha;
float	_RotateUVs;
float	_TransformUVs_RGBOnly;
float2	_TransformUVs_RotationCenter;

//----------------------------------------------------------------------------

struct Attributes
{
	float3 positionOS	: POSITION;
	UNITY_VERTEX_INPUT_INSTANCE_ID
};

struct Varyings
{
	float4 positionHCS					: SV_POSITION;
	float4 color						: COLOR0;
	float4 emissive						: COLOR1;		// .rgb = emi, .w = animBlend cursor frac
	float4 uv							: TEXCOORD0;	// .xy = atlas-mapped primary UV (UNTRANSFORMED), .zw = atlas-mapped blend UV
	float4 transformUVData				: TEXCOORD1;	// .xy = uv scale, .zw = uv offset (TransformUVs)
	float2 transformUVRotateFrameLerp	: TEXCOORD2;	// .x = uv rotation, .y = frameLerp (atlas slot + blend cursor)
	float  alphaCursor					: TEXCOORD3;	// AlphaRemap.Cursor : V coord into the alpha-remap LUT
	float3 normalWS						: TEXCOORD4;
	float4 tangentWS					: TEXCOORD5;	// .w = bitangent sign
	float3 positionWS					: TEXCOORD6;
};

//----------------------------------------------------------------------------

Varyings vert(Attributes IN, uint instanceID : SV_InstanceID)
{
	Varyings OUT = (Varyings)0;
	float3 worldPos;
	PKFx_GPUBillboardVertex(IN.positionOS, instanceID, worldPos,
		OUT.color, OUT.emissive, OUT.uv,
		OUT.transformUVData, OUT.transformUVRotateFrameLerp, OUT.alphaCursor,
		OUT.normalWS, OUT.tangentWS);
	OUT.positionHCS = TransformWorldToHClip(worldPos);
	OUT.positionWS = worldPos;
	return OUT;
}

//----------------------------------------------------------------------------

float4 frag(Varyings IN, FRONT_FACE_TYPE facing : FRONT_FACE_SEMANTIC) : SV_Target
{
	float2 uv0, uv1, oldUV0, oldUV1, dUVdx, dUVdy;
	float frameLerpOut;
	PKFx_GPUTransformUVs(
		IN.uv.xy, IN.uv.zw, IN.transformUVRotateFrameLerp.y,
		IN.transformUVRotateFrameLerp.x, IN.transformUVData, _TransformUVs_RotationCenter,
		uv0, uv1, oldUV0, oldUV1, dUVdx, dUVdy, frameLerpOut);

	float4 baseCol = SAMPLE_TEXTURE2D(_MainTex, sampler_MainTex, PKFx_GPUBillboardTexCoord(uv0));

#if defined(PK_HAS_ATLAS_WITH_BLEND)
	float4 baseCol1 = SAMPLE_TEXTURE2D(_MainTex, sampler_MainTex, PKFx_GPUBillboardTexCoord(uv1));
	baseCol = lerp(baseCol, baseCol1, IN.emissive.w);
#endif

#if defined(PK_HAS_TRANSFORM_UVS)
	if (_TransformUVs_RGBOnly > 0.5)
	{
		float aSrc = SAMPLE_TEXTURE2D(_MainTex, sampler_MainTex, PKFx_GPUBillboardTexCoord(oldUV0)).a;
		#if defined(PK_HAS_ATLAS_WITH_BLEND)
			float aSrc1 = SAMPLE_TEXTURE2D(_MainTex, sampler_MainTex, PKFx_GPUBillboardTexCoord(oldUV1)).a;
			aSrc = lerp(aSrc, aSrc1, IN.emissive.w);
		#endif
		baseCol.a = aSrc;
	}
#endif

#if defined(PK_HAS_DIFFUSE_RAMP)
	baseCol.rgb = SAMPLE_TEXTURE2D(_DiffuseRampMap, sampler_DiffuseRampMap, float2(baseCol.r, 0.5)).rgb;
#endif

	float4 col = float4(baseCol * IN.color);

#if defined(PK_HAS_ALPHA_REMAP)
	col.a = SAMPLE_TEXTURE2D(_AlphaMap, sampler_AlphaMap, float2(col.a, IN.alphaCursor)).r;
#endif

	float3 emission = (float3)0;
#if defined(PK_HAS_EMISSIVE_BASIC) || defined(PK_HAS_EMISSIVE_WITH_RAMP)
	float3 emiTex = SAMPLE_TEXTURE2D(_EmissiveMap, sampler_EmissiveMap, PKFx_GPUBillboardTexCoord(uv0)).rgb;
	#if defined(PK_HAS_EMISSIVE_WITH_RAMP)
		emiTex = SAMPLE_TEXTURE2D(_EmissiveRampMap, sampler_EmissiveRampMap, float2(emiTex.r, 0.5)).rgb;
	#endif
	emission = emiTex * IN.emissive.rgb;
#endif

#if defined(PK_BLEND_MASKED)
	clip(col.a - _CutOutAlpha);
#endif

	// flipV: billboards sample the normal map V-flipped, matching SampleParticleNormalMapTransformed.
	half3 normalTS = PKFx_GPUSampleNormalTS(uv0, true, IS_FRONT_VFACE(facing, 1.0, -1.0));
	return PKFx_GPULitFragment(IN.positionWS, IN.positionHCS, IN.normalWS, IN.tangentWS,
							   normalTS, half4(col), half3(emission));
}

//----------------------------------------------------------------------------
// Shadow caster
//----------------------------------------------------------------------------

struct ShadowVaryings
{
	float4 positionHCS	: SV_POSITION;
	float2 uv			: TEXCOORD0;
	float  alpha		: TEXCOORD1;
};

ShadowVaryings shadowVert(Attributes IN, uint instanceID : SV_InstanceID)
{
	ShadowVaryings OUT = (ShadowVaryings)0;
	float3 worldPos;
	float3 normalWS;
	float4 tangentWS;
	float4 color;
	float4 emissive;
	float4 uv;
	float4 transformUVData;
	float2 transformUVRotateFrameLerp;
	float  alphaCursor;

	PKFx_GPUBillboardVertex(IN.positionOS, instanceID, worldPos,
		color, emissive, uv, transformUVData, transformUVRotateFrameLerp, alphaCursor,
		normalWS, tangentWS);

	OUT.positionHCS = PKFx_GPUShadowPositionHClip(worldPos, normalWS);
	OUT.uv = uv.xy;
	OUT.alpha = color.a;
	return OUT;
}

float4 shadowFrag(ShadowVaryings IN) : SV_Target
{
#if defined(PK_BLEND_MASKED)
	float alpha = SAMPLE_TEXTURE2D(_MainTex, sampler_MainTex, PKFx_GPUBillboardTexCoord(IN.uv)).a * IN.alpha;
	clip(alpha - _CutOutAlpha);
#endif
	return 0;
}

#endif // PKFX_URP_GPU_PROCEDURAL_LIT_INCLUDED
