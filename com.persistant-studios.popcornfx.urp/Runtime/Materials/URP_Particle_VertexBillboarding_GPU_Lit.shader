//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------

Shader "PopcornFX/URP/Particle_VertexBillboarding_GPU_Lit"
{
	Properties
	{
		_MainTex			("Sprite Texture",			2D)		= "white" {}
		_AlphaMap			("Alpha Remap Texture",		2D)		= "white" {}
		_DiffuseRampMap		("Diffuse Ramp Texture",	2D)		= "white" {}
		_EmissiveMap		("Emissive Texture",		2D)		= "black" {}
		_EmissiveRampMap	("Emissive Ramp Texture",	2D)		= "white" {}
		_NormalMap			("Normal Map",				2D)		= "bump" {}
		_Roughness			("Roughness",				Float)	= 1
		_Metalness			("Metalness",				Float)	= 0
		_AtlasRects			("Atlas Rects",				2D)		= "black" {}
		_AtlasCount			("Atlas Count",				Float)	= 1
		_SrcBlendMode		("Src Blend",				Int)	= 5
		_DstBlendMode		("Dst Blend",				Int)	= 10
		_CutOutAlpha		("CutOut Alpha",			Float)	= 0.5
		_RotateUVs			("Rotate UVs",				Float)	= 0
		_TransformUVs_RGBOnly("Transform UVs RGB Only",	Float)	= 0
		_TransformUVs_RotationCenter("Transform UVs Rotation Center",	Vector)	= (0, 0, 0, 0)
		_BillboardMode		("Billboard Mode",			Int)	= 0
	}

	SubShader
	{
		Tags
		{
			"Queue"				= "Transparent"
			"IgnoreProjector"	= "True"
			"RenderType"		= "Transparent"
			"RenderPipeline"	= "UniversalPipeline"
		}

		Cull Off
		ZWrite Off
		ZTest LEqual
		Blend [_SrcBlendMode] [_DstBlendMode]

		Pass
		{
			Name "ForwardLit"
			Tags { "LightMode" = "UniversalForward" }

			HLSLPROGRAM
			#pragma vertex		vert
			#pragma fragment	frag
			#pragma target		4.5
			#pragma multi_compile_instancing

			#pragma shader_feature _ PK_HAS_DIFFUSE_MAP
			#pragma shader_feature _ PK_HAS_ALPHA_REMAP
			#pragma shader_feature _ PK_HAS_DIFFUSE_RAMP
			#pragma shader_feature _ PK_HAS_EMISSIVE_BASIC PK_HAS_EMISSIVE_WITH_RAMP PK_HAS_EMISSIVE_NONE
			#pragma shader_feature _ PK_HAS_ATLAS_BASIC PK_HAS_ATLAS_WITH_BLEND PK_HAS_ATLAS_NONE
			#pragma shader_feature _ PK_HAS_ROTATE_UVS
			#pragma shader_feature _ PK_HAS_TRANSFORM_UVS
			#pragma shader_feature _ BB_SizeFloat2

			#pragma multi_compile _ _MAIN_LIGHT_SHADOWS _MAIN_LIGHT_SHADOWS_CASCADE
			#pragma multi_compile _ _ADDITIONAL_LIGHTS
			#pragma multi_compile_fragment _ _ADDITIONAL_LIGHT_SHADOWS
			#pragma multi_compile_fragment _ _SHADOWS_SOFT

			#define PK_BLEND_TRANSPARENT 1

			#include "URP_ParticleProceduralShader_GPU_Lit.hlsl"
			ENDHLSL
		}

		Pass
		{
			Name "ShadowCaster"
			Tags { "LightMode" = "ShadowCaster" }

			ZWrite On
			ZTest LEqual
			ColorMask 0
			Cull Off

			HLSLPROGRAM
			#pragma vertex		shadowVert
			#pragma fragment	shadowFrag
			#pragma target		4.5
			#pragma multi_compile_instancing
			#pragma multi_compile_vertex _ _CASTING_PUNCTUAL_LIGHT_SHADOW
			#pragma shader_feature _ BB_SizeFloat2

			#define PK_BLEND_TRANSPARENT 1

			#include "URP_ParticleProceduralShader_GPU_Lit.hlsl"
			ENDHLSL
		}
	}

	Fallback Off
}
