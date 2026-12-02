//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------

Shader "PopcornFX/URP/Mesh_GPU_Opaque"
{
	Properties
	{
		_MainTex			("Diffuse Texture",			2D)		= "white" {}
		_AlphaMap			("Alpha Remap Texture",		2D)		= "white" {}
		_DiffuseRampMap		("Diffuse Ramp Texture",	2D)		= "white" {}
		_EmissiveMap		("Emissive Texture",		2D)		= "black" {}
		_EmissiveRampMap	("Emissive Ramp Texture",	2D)		= "white" {}
		_CutOutAlpha		("CutOut Alpha",			Float)	= 0.5
		_NoColorStreamDefault("No Color Stream Default", Vector) = (1,1,1,1)
		_TransformUVs_RGBOnly("Transform UVs RGB Only",	Float)	= 0
		_TransformUVs_RotationCenter("Transform UVs Rotation Center",	Vector)	= (0, 0, 0, 0)
		_Cull				("Cull Mode",				Int)	= 2
	}

	SubShader
	{
		Tags
		{
			"Queue"				= "Geometry"
			"IgnoreProjector"	= "True"
			"RenderType"		= "Opaque"
			"RenderPipeline"	= "UniversalPipeline"
		}

		Cull [_Cull]
		Lighting Off
		ZWrite On
		ZTest LEqual
		Blend Off

		Pass
		{
			HLSLPROGRAM
			#pragma vertex		vert
			#pragma fragment	frag
			#pragma target		4.5
			#pragma multi_compile_instancing

			#pragma shader_feature _ PK_HAS_DIFFUSE_MAP
			#pragma shader_feature _ PK_HAS_ALPHA_REMAP
			#pragma shader_feature _ PK_HAS_DIFFUSE_RAMP
			#pragma shader_feature _ PK_HAS_EMISSIVE_BASIC PK_HAS_EMISSIVE_WITH_RAMP PK_HAS_EMISSIVE_NONE
			#pragma shader_feature _ PK_HAS_TRANSFORM_UVS

			#define PK_BLEND_OPAQUE 1

			#include "URP_MeshProceduralShader_GPU.hlsl"
			ENDHLSL
		}
	}

	Fallback Off
}
