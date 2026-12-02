//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL. All Rights Reserved.
// https://www.popcornfx.com/terms-and-conditions/
//----------------------------------------------------------------------------

Shader "PopcornFX/Particle_VertexBillboarding_GPU"
{
	Properties
	{
		_TintColor			("Tint",            Color) = (1,1,1,1)
		_DebugSize			("Debug fixed size", Float) = 0.1
		_SrcBlendMode		("Src Blend",        Int)   = 5  // SrcAlpha
		_DstBlendMode		("Dst Blend",        Int)   = 10 // OneMinusSrcAlpha
	}

	SubShader
	{
		Tags { "Queue" = "Transparent" "RenderType" = "Transparent" "IgnoreProjector" = "True" }

		Cull Off
		Lighting Off
		ZWrite Off
		ZTest LEqual
		Blend [_SrcBlendMode] [_DstBlendMode]

		Pass
		{
			CGPROGRAM
			#pragma vertex			vert
			#pragma fragment		frag
			#pragma target			4.5
			#pragma multi_compile_instancing

			#include "UnityCG.cginc"
			#include "UnityIndirect.cginc"

			//----------------------------------------------------------------------------
			// Bindings: must match PKFxProceduralRendererGPU.cs property IDs.
			//----------------------------------------------------------------------------

			ByteAddressBuffer	_PKFxParticleSOA;

			// One entry per particle medium batched into this renderer; they share _PKFxParticleSOA,
			// so these offsets are absolute. Layout MUST mirror
			// PKFxProceduralRendererGPU.SFieldOffsets exactly.
			struct SPKFxSlot
			{
				int _ParticleStrideBytes;
				int _PositionOffset;
				int _SizeOffset;
				int _Size2Offset;
				int _RotationOffset;
				int _AxisOffset;			// Axis0
				int _Axis1Offset;			// Axis1 (PlaneAligned normal)
				int _ColorOffset;
				int _EmissiveOffset;
				int _AlphaCursorOffset;
				int _TextureIdOffset;
				int _UVScaleOffset;			// float2 per particle (TransformUVs)
				int _UVOffsetOffset;		// float2 per particle (TransformUVs)
				int _UVRotateOffset;		// float  per particle, radians (TransformUVs)
				int _ScaleOffset;			// mesh only
				int _OrientationOffset;		// mesh only
				int _EnabledOffset;
				int _Flags;					// GPUStorageFlags::EGPUStorageFlags
				int _ParticleCount;			// particles copied for the frame: the live count drawn never exceeds it
				int _Padding0;
			};

			StructuredBuffer<SPKFxSlot>	_PKFxSlots;
			int							_PKFxSlotCount;		// slot capacity: one RenderMeshIndirect command per slot

			uint PKFx_ResolveSlot()
			{
				return GetCommandID(0) % (uint)max(_PKFxSlotCount, 1);
			}

			float4	_TintColor;
			float	_DebugSize;

			
			float3 LoadParticlePosition(SPKFxSlot slot, uint particleId)
			{
				uint addr = (uint)slot._PositionOffset + particleId * 12u;
				return asfloat(_PKFxParticleSOA.Load3(addr));
			}

			float LoadParticleSize(SPKFxSlot slot, uint particleId)
			{
				if (slot._SizeOffset < 0)
					return _DebugSize;
				uint addr = (uint)slot._SizeOffset + particleId * 4u;
				return asfloat(_PKFxParticleSOA.Load(addr));
			}

			float4 LoadParticleColor(SPKFxSlot slot, uint particleId)
			{
				if (slot._ColorOffset < 0)
					return _TintColor;
				uint addr = (uint)slot._ColorOffset + particleId * 16u;
				return asfloat(_PKFxParticleSOA.Load4(addr)) * _TintColor;
			}

			//----------------------------------------------------------------------------

			struct v2f
			{
				float4	pos		: SV_POSITION;
				float4	color	: COLOR0;
				float2	uv		: TEXCOORD0;
			};

			v2f vert(float4 vertex : POSITION, uint instanceId : SV_InstanceID)
			{
				SPKFxSlot	slot = _PKFxSlots[PKFx_ResolveSlot()];
				uint		localId = instanceId;

				float3 worldCenter = LoadParticlePosition(slot, localId);
				const bool	alive  = localId < (uint)slot._ParticleCount &&
									 (slot._EnabledOffset < 0 || _PKFxParticleSOA.Load((uint)slot._EnabledOffset + localId * 4u) != 0u);
				float  size        = alive ? LoadParticleSize(slot, localId) : 0.0;
				float4 color       = LoadParticleColor(slot, localId);

				float3 viewCenter = mul(UNITY_MATRIX_V, float4(worldCenter, 1.0)).xyz;
				float3 viewOffset = float3(vertex.xy * size, 0.0);
				float3 viewPos    = viewCenter + viewOffset;

				v2f o;
				o.pos   = mul(UNITY_MATRIX_P, float4(viewPos, 1.0));
				o.color = color;
				o.uv    = vertex.xy + 0.5; // [0,1]
				return o;
			}

			fixed4 frag(v2f i) : SV_Target
			{

				float2 d = i.uv * 2.0 - 1.0;
				float  r2 = dot(d, d);
				clip(1.0 - r2);
				float alpha = saturate(1.0 - r2) * i.color.a;
				return float4(i.color.rgb, alpha);
			}
			ENDCG
		}
	}

	Fallback Off
}
