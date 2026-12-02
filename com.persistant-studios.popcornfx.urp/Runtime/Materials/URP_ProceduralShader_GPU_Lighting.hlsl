//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------

// URP lighting for the GPU-storage drawers: shared across all particles
//----------------------------------------------------------------------------

#ifndef PKFX_URP_GPU_LIGHTING_INCLUDED
#define PKFX_URP_GPU_LIGHTING_INCLUDED

#include "Packages/com.unity.render-pipelines.universal/ShaderLibrary/Lighting.hlsl"

// Named as PKFxShaderInputBindings writes them for a lit batch. No roughness/metalness map:
// m_RoughMetalMapPropertyName is empty on every shipped lit binding.
TEXTURE2D(_NormalMap);		SAMPLER(sampler_NormalMap);

float	_Roughness;
float	_Metalness;

// Not a plain UnpackNormal, to match the CPU lit path: SampleNormalMapImplem
// (PKFxShaderCode/CustomFunctions/SampleParticleTexture.cginc) flips V for billboards and negates
// Y, and the PK_Normal subgraph negates Z on back faces.
half3	PKFx_GPUSampleNormalTS(float2 uv, bool flipV, float facingSign)
{
	float2	st = float2(uv.x, flipV ? 1.0 - uv.y : uv.y);
	half3	normalTS = UnpackNormal(SAMPLE_TEXTURE2D(_NormalMap, sampler_NormalMap, st));
	normalTS.y = -normalTS.y;
	normalTS.z *= half(facingSign);
	return normalTS;
}

half4	PKFx_GPULitFragment(float3 positionWS, float4 positionCS, float3 normalWS, float4 tangentWS,
							half3 normalTS, half4 baseColor, half3 emission)
{
	float3	nrm = normalize(normalWS);
	float3	tgt = tangentWS.xyz - nrm * dot(nrm, tangentWS.xyz);
	float	tgtLen = length(tgt);

	// A billboard's tangent collapses onto its normal at bending factor 1, and a mesh may ship
	// none at all: keep the geometric normal rather than normalize a zero vector into NaNs.
	half3x3	tangentToWorld = half3x3(half3(1, 0, 0), half3(0, 1, 0), half3(nrm));
	if (tgtLen > 1e-5)
	{
		tgt /= tgtLen;
		float3	bit = cross(nrm, tgt) * tangentWS.w;
		tangentToWorld = half3x3(half3(tgt), half3(bit), half3(nrm));
		nrm = normalize(TransformTangentToWorld(normalTS, tangentToWorld));
	}

	SurfaceData	surface = (SurfaceData)0;
	surface.albedo				= baseColor.rgb;
	surface.metallic			= saturate(half(_Metalness));
	surface.smoothness			= saturate(1.0h - half(_Roughness));
	surface.normalTS			= normalTS;
	surface.emission			= emission;
	surface.occlusion			= 1.0h;
	surface.alpha				= baseColor.a;

	InputData	input = (InputData)0;
	input.positionWS			= positionWS;
	input.positionCS			= positionCS;
	input.normalWS				= nrm;
	input.viewDirectionWS		= half3(normalize(GetWorldSpaceViewDir(positionWS)));
	input.shadowCoord			= TransformWorldToShadowCoord(positionWS);
	input.fogCoord				= 0.0h;
	input.vertexLighting		= half3(0, 0, 0);
	input.bakedGI				= SampleSHPixel(SampleSHVertex(half3(nrm)), half3(nrm));
	input.normalizedScreenSpaceUV = GetNormalizedScreenSpaceUV(positionCS);
	input.shadowMask			= half4(1, 1, 1, 1);
	input.tangentToWorld		= tangentToWorld;

	return UniversalFragmentPBR(input, surface);
}

//----------------------------------------------------------------------------

// Set by ShadowUtils.SetupShadowCasterConstantBuffer. URP's own ShadowCasterPass.hlsl cannot be
// reused: its vertex stage reads a mesh POSITION, and here the position comes from the stream.
float3	_LightDirection;
float3	_LightPosition;

float4	PKFx_GPUShadowPositionHClip(float3 positionWS, float3 normalWS)
{
#if _CASTING_PUNCTUAL_LIGHT_SHADOW
	float3	lightDirectionWS = normalize(_LightPosition - positionWS);
#else
	float3	lightDirectionWS = _LightDirection;
#endif
	float4	positionCS = TransformWorldToHClip(ApplyShadowBias(positionWS, normalWS, lightDirectionWS));
	return ApplyShadowClamping(positionCS);
}

#endif // PKFX_URP_GPU_LIGHTING_INCLUDED
