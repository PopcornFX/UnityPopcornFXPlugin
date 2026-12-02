//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------

// Text-shader entry point for GPU-simulated mesh particles. The instancing math lives in
// URP_MeshProceduralShader_GPU_Core.hlsl so a ShaderGraph wrapper can share it without dragging in
// texture declarations.
//----------------------------------------------------------------------------

#ifndef PKFX_URP_GPU_MESH_INCLUDED
#define PKFX_URP_GPU_MESH_INCLUDED

#include "URP_MeshProceduralShader_GPU_Core.hlsl"
#include "Packages/com.unity.render-pipelines.universal/ShaderLibrary/SurfaceInput.hlsl"

//----------------------------------------------------------------------------
// Material properties (text-shader only; ShaderGraph variants declare these via graph properties).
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
float	_TransformUVs_RGBOnly;
float2	_TransformUVs_RotationCenter;

//----------------------------------------------------------------------------
// Vertex / fragment IO.
//----------------------------------------------------------------------------

struct Attributes
{
	float3 positionOS	: POSITION;
	float3 normalOS		: NORMAL;
	float2 uv			: TEXCOORD0;
	UNITY_VERTEX_INPUT_INSTANCE_ID
};

struct Varyings
{
	float4 positionHCS			: SV_POSITION;
	float4 color				: COLOR0;
	float4 emissive				: COLOR1;
	float2 uv					: TEXCOORD0;
	float4 transformUVData		: TEXCOORD1;	// .xy = uv scale, .zw = uv offset (TransformUVs)
	float2 transformUVRotAlpha	: TEXCOORD2;	// .x = uv rotation, .y = alpha-remap cursor
	float3 normalWS				: TEXCOORD3;
};

//----------------------------------------------------------------------------

Varyings vert(Attributes IN, uint instanceID : SV_InstanceID)
{
	Varyings OUT = (Varyings)0;
	float3 worldPos;
	float3 worldNormal;
	float  uvRotate;
	float  alphaCursor;

	PKFx_GPUMeshVertex(IN.positionOS, IN.normalOS, instanceID,
		worldPos, worldNormal,
		OUT.color, OUT.emissive,
		OUT.transformUVData, uvRotate, alphaCursor);

	OUT.positionHCS = TransformWorldToHClip(worldPos);
	OUT.normalWS = worldNormal;
	OUT.uv = TRANSFORM_TEX(IN.uv, _MainTex);
	OUT.transformUVRotAlpha = float2(uvRotate, alphaCursor);
	return OUT;
}

//----------------------------------------------------------------------------

float4 frag(Varyings IN) : SV_Target
{
	float2 uv = IN.uv;
	float2 uvT = PKFx_GPUMeshTransformUVs(uv, IN.transformUVRotAlpha.x, IN.transformUVData, _TransformUVs_RotationCenter);

	float4 baseCol = SAMPLE_TEXTURE2D(_MainTex, sampler_MainTex, frac(uvT));

#if defined(PK_HAS_TRANSFORM_UVS)
	if (_TransformUVs_RGBOnly > 0.5)
		baseCol.a = SAMPLE_TEXTURE2D(_MainTex, sampler_MainTex, uv).a;
#endif

#if defined(PK_HAS_DIFFUSE_RAMP)
	baseCol.rgb = SAMPLE_TEXTURE2D(_DiffuseRampMap, sampler_DiffuseRampMap, float2(baseCol.r, 0.5)).rgb;
#endif

	float4 col = baseCol * IN.color;

#if defined(PK_HAS_ALPHA_REMAP)
	col.a = SAMPLE_TEXTURE2D(_AlphaMap, sampler_AlphaMap, float2(col.a, IN.transformUVRotAlpha.y)).r;
#endif

#if defined(PK_HAS_EMISSIVE_BASIC) || defined(PK_HAS_EMISSIVE_WITH_RAMP)
	float3 emiTex = SAMPLE_TEXTURE2D(_EmissiveMap, sampler_EmissiveMap, frac(uvT)).rgb;
	#if defined(PK_HAS_EMISSIVE_WITH_RAMP)
		emiTex = SAMPLE_TEXTURE2D(_EmissiveRampMap, sampler_EmissiveRampMap, float2(emiTex.r, 0.5)).rgb;
	#endif
	col.rgb += emiTex * IN.emissive.rgb;
#endif

#if defined(PK_BLEND_OPAQUE)
	// No keyword for the masked blend mode: PKFxShaderInputBindings writes the threshold into
	// _CutOutAlpha and leaves it at 0 for Solid, where this clips nothing.
	clip(col.a - _CutOutAlpha);
#endif
	return col;
}

#endif // PKFX_URP_GPU_MESH_INCLUDED
