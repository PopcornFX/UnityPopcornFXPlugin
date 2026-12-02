//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL. All Rights Reserved.
// https://www.popcornfx.com/terms-and-conditions/
//----------------------------------------------------------------------------

using System;
using System.Runtime.InteropServices;
using UnityEngine;
using UnityEngine.Rendering;

namespace PopcornFX
{
	[DisallowMultipleComponent]
	public class PKFxProceduralRendererGPU : MonoBehaviour
	{
		[StructLayout(LayoutKind.Sequential)]
		public struct SFieldOffsets
		{
			public int	m_ParticleStrideBytes;
			public int	m_PositionOffset;
			public int	m_SizeOffset;
			public int	m_Size2Offset;
			public int	m_RotationOffset;
			public int	m_AxisOffset;					// Axis0: forward/velocity for AxisAligned*, in-plane forward for PlaneAligned
			public int	m_Axis1Offset;					// Axis1: plane normal (only used by PlaneAligned)
			public int	m_ColorOffset;
			public int	m_EmissiveOffset;				// float3 or float4 per particle, see m_Flags bit 1
			public int	m_AlphaCursorOffset;
			public int	m_TextureIdOffset;
			public int	m_UVScaleOffset;				// float2 per particle (TransformUVs)
			public int	m_UVOffsetOffset;				// float2 per particle (TransformUVs)
			public int	m_UVRotateOffset;				// float  per particle, radians (TransformUVs)

			// Mesh only:
			public int	m_ScaleOffset;					// float or float3 per particle, see m_Flags bit 0
			public int	m_OrientationOffset;			// quaternion (float4) per particle
			public int	m_EnabledOffset;				// renderer 'Enabled' pin, one u32 per particle
			public int	m_Flags;						// bit 0: the scale stream is a float3, bit 1: the emissive stream is a float3

			public int	m_ParticleCount;				// particles copied for the frame: the live count drawn never exceeds it
			public int	m_Padding0;
		}

		//----------------------------------------------------------------------------

		private static readonly int kId_ParticleSOA		= Shader.PropertyToID("_PKFxParticleSOA");
		private static readonly int kId_BillboardInfo	= Shader.PropertyToID("_PKFxBillboardInfo");
		private static readonly int kId_AtlasInfo		= Shader.PropertyToID("_PKFxAtlasInfo");
		private static readonly int kId_AtlasCount		= Shader.PropertyToID("_AtlasCount");
		private static readonly int kId_Slots			= Shader.PropertyToID("_PKFxSlots");
		private static readonly int kId_SlotCount		= Shader.PropertyToID("_PKFxSlotCount");

		[SerializeField]
		private Bounds			m_Bounds = new Bounds(Vector3.zero, Vector3.one * 1000.0f);

		private int				m_GUID = -1;
		[SerializeField]
		private Material		m_Material;
		private Mesh			m_QuadMesh;				// const billboarding mesh

		// Every medium the frame collector batched into this renderer lives in one SOA buffer, one
		private ComputeBuffer	m_ParticleSOABuffer;	// sim output SOA, every slot end to end
		private ComputeBuffer	m_SlotTable;			// one SFieldOffsets per slot
		private GraphicsBuffer	m_DrawIndirectArgs;		// one IndirectDrawIndexedArgs per slot
		private ComputeBuffer	m_BillboardInfo;		// per drawRequest info, shared by every slot
		private ComputeBuffer	m_AtlasInfo;			// atlas rectangles, shared by every slot
		private MaterialPropertyBlock	m_PropertyBlock;

		private int				m_SlotCount;
		private int				m_IndexCountPerInstance;
		private bool			m_Ready;
		private bool			m_CastShadows;

		// Replaced buffers can't be released on the spot: the render thread may still be recording
		// CopyBufferRegion against their ID3D12Resource* for frames running
		private const int		kRetiredFrameDelay = 4;

		private struct SRetiredBuffer
		{
			public IDisposable		m_Buffer;
			public int				m_RetiredFrame;
		}
		private readonly System.Collections.Generic.List<SRetiredBuffer> m_RetiredBuffers = new System.Collections.Generic.List<SRetiredBuffer>();

		//----------------------------------------------------------------------------

		public int		GUID	{ get { return m_GUID; } }
		public Bounds	Bounds	{ get { return m_Bounds; } set { m_Bounds = value; } }

		public void Init(int guid, Material mat, int billboardMode, bool castShadows)
		{
			m_GUID = guid;
			m_Material = mat;
			m_CastShadows = castShadows;
			bool isCapsule = (billboardMode == 4);
			m_QuadMesh = isCapsule ? _BuildUnitCapsuleMesh() : _BuildUnitQuadMesh();
			m_IndexCountPerInstance = isCapsule ? 12 : 6; // 4 triangles for capsule, 2 for quad
			m_PropertyBlock = new MaterialPropertyBlock();

			m_Ready = false;
		}

		// One call per layout, not per slot: the batch shares a single set of buffers.
		public void ConfigureLayout(int		slotCount,
									int		totalSOAByteSize,
									int		billboardInfoCount,		// in 8-byte elements
									int		atlasInfoCount,			// in 16-byte elements
									out IntPtr outParticleSOA,
									out IntPtr outSlotTable,
									out IntPtr outIndirectArgs,
									out IntPtr outBillboardInfo,
									out IntPtr outAtlasInfo)
		{
			outParticleSOA = IntPtr.Zero;
			outSlotTable = IntPtr.Zero;
			outIndirectArgs = IntPtr.Zero;
			outBillboardInfo = IntPtr.Zero;
			outAtlasInfo = IntPtr.Zero;

			if (slotCount <= 0 || totalSOAByteSize <= 0)
				return;

			m_Ready = false;
			_FlushRetiredBuffers(false);

			_RetireBuffer(ref m_ParticleSOABuffer);
			_RetireBuffer(ref m_SlotTable);
			_RetireBuffer(ref m_DrawIndirectArgs);
			_RetireBuffer(ref m_BillboardInfo);
			_RetireBuffer(ref m_AtlasInfo);

			m_SlotCount = slotCount;

			// Raw byte-addressed: the shader decodes each semantic by offset. Rounded up because the
			// per-medium stride carries no 4-byte alignment guarantee.
			m_ParticleSOABuffer = new ComputeBuffer((totalSOAByteSize + 3) / 4, 4, ComputeBufferType.Raw);
			m_SlotTable = new ComputeBuffer(slotCount, Marshal.SizeOf<SFieldOffsets>(), ComputeBufferType.Structured);

			// Zero instances: a slot native has not fed yet draws nothing until it copies a live count in.
			GraphicsBuffer.IndirectDrawIndexedArgs[]	seed = new GraphicsBuffer.IndirectDrawIndexedArgs[slotCount];
			for (int i = 0; i < slotCount; ++i)
				seed[i].indexCountPerInstance = (uint)m_IndexCountPerInstance;
			m_DrawIndirectArgs = new GraphicsBuffer(GraphicsBuffer.Target.IndirectArguments, slotCount, GraphicsBuffer.IndirectDrawIndexedArgs.size);
			m_DrawIndirectArgs.SetData(seed);

			if (billboardInfoCount > 0)
				m_BillboardInfo = new ComputeBuffer(billboardInfoCount, 8, ComputeBufferType.Default);
			if (atlasInfoCount > 0)
				m_AtlasInfo = new ComputeBuffer(atlasInfoCount, 16, ComputeBufferType.Default);

			_BindSharedToMaterial();
			if (m_Material != null)
				m_Material.SetFloat(kId_AtlasCount, (float)atlasInfoCount);

			outParticleSOA		= m_ParticleSOABuffer	!= null ? m_ParticleSOABuffer.GetNativeBufferPtr()	: IntPtr.Zero;
			outSlotTable		= m_SlotTable			!= null ? m_SlotTable.GetNativeBufferPtr()			: IntPtr.Zero;
			outIndirectArgs		= m_DrawIndirectArgs	!= null ? m_DrawIndirectArgs.GetNativeBufferPtr()	: IntPtr.Zero;
			outBillboardInfo	= m_BillboardInfo		!= null ? m_BillboardInfo.GetNativeBufferPtr()		: IntPtr.Zero;
			outAtlasInfo		= m_AtlasInfo			!= null ? m_AtlasInfo.GetNativeBufferPtr()			: IntPtr.Zero;

			m_Ready = (m_Material != null) && (m_DrawIndirectArgs != null) &&
					  (m_ParticleSOABuffer != null) && (m_SlotTable != null);
		}

		//----------------------------------------------------------------------------

		private void _BindSharedToMaterial()
		{
			if (m_Material == null)
				return;

			if (m_BillboardInfo != null)
				m_Material.SetBuffer(kId_BillboardInfo, m_BillboardInfo);
			if (m_AtlasInfo != null)
				m_Material.SetBuffer(kId_AtlasInfo, m_AtlasInfo);
		}

		//----------------------------------------------------------------------------

		private void _RetireBuffer<T>(ref T buffer) where T : class, IDisposable
		{
			if (buffer == null)
				return;
			m_RetiredBuffers.Add(new SRetiredBuffer { m_Buffer = buffer, m_RetiredFrame = Time.frameCount });
			buffer = null;
		}

		private void _FlushRetiredBuffers(bool force)
		{
			for (int i = m_RetiredBuffers.Count - 1; i >= 0; --i)
			{
				if (!force && Time.frameCount - m_RetiredBuffers[i].m_RetiredFrame < kRetiredFrameDelay)
					continue;
				if (m_RetiredBuffers[i].m_Buffer != null)
					m_RetiredBuffers[i].m_Buffer.Dispose();
				m_RetiredBuffers.RemoveAt(i);
			}
		}

		// Immediate release: only safe at teardown, use _RetireBuffer while rendering.
		private void _ReleaseSizedBuffers()
		{
			_ReleaseNow(ref m_ParticleSOABuffer);
			_ReleaseNow(ref m_SlotTable);
			_ReleaseNow(ref m_BillboardInfo);
			_ReleaseNow(ref m_AtlasInfo);
			m_SlotCount = 0;
		}

		private static void _ReleaseNow<T>(ref T buffer) where T : class, IDisposable
		{
			if (buffer == null)
				return;
			buffer.Dispose();
			buffer = null;
		}

		//----------------------------------------------------------------------------

		public void Shutdown()
		{
			// Teardown cannot wait out kRetiredFrameDelay, so tell native to drop the resource
			// pointers first: otherwise EmitDrawCall keeps copying into buffers we release below.
			if (m_GUID >= 0)
				PKFxManagerImpl.InvalidateGPUStorageBuffers(m_GUID);

			_ReleaseSizedBuffers();
			_FlushRetiredBuffers(true);
			_ReleaseNow(ref m_DrawIndirectArgs);
			if (m_QuadMesh != null)
			{
				Destroy(m_QuadMesh);
				m_QuadMesh = null;
			}
			m_Ready = false;
		}

		//----------------------------------------------------------------------------

		private void OnDestroy()
		{
			Shutdown();
		}

		//----------------------------------------------------------------------------
		private void LateUpdate()
		{
			_FlushRetiredBuffers(false);
			if (!m_Ready)
				return;

			// On the property block rather than the material: slots share one generated material asset.
			m_PropertyBlock.SetBuffer(kId_ParticleSOA, m_ParticleSOABuffer);
			m_PropertyBlock.SetBuffer(kId_Slots, m_SlotTable);
			m_PropertyBlock.SetInt(kId_SlotCount, m_SlotCount);

			RenderParams	renderParams = new RenderParams(m_Material)
			{
				worldBounds			= m_Bounds,
				matProps			= m_PropertyBlock,
				shadowCastingMode	= m_CastShadows ? ShadowCastingMode.On : ShadowCastingMode.Off,
				receiveShadows		= false,
				layer				= gameObject.layer,
				lightProbeUsage		= LightProbeUsage.Off,
			};
			Graphics.RenderMeshIndirect(renderParams, m_QuadMesh, m_DrawIndirectArgs, m_SlotCount);
		}

		//----------------------------------------------------------------------------

#if UNITY_EDITOR
		private void OnDrawGizmos()
		{
			if (!m_Ready)
				return;
			Gizmos.color = new Color(1f, 0.5f, 0f, 0.4f);
			Gizmos.DrawWireCube(m_Bounds.center, m_Bounds.size);
		}
#endif

		//----------------------------------------------------------------------------

		private static Mesh _BuildUnitQuadMesh()
		{
			// Unit quad in local space. DrawMeshInstancedIndirect needs a submesh with
			// topology; the vertex shader does all per-particle placement by decoding
			// the SOA at SV_VertexID / SV_InstanceID, so the mesh only dictates how
			// many verts/indices the VS runs per instance.

			Mesh m = new Mesh { name = "PKFx_ProceduralGPU_Quad" };
			m.SetVertices(new[] {
				new Vector3(-0.5f, -0.5f, 0f),
				new Vector3( 0.5f, -0.5f, 0f),
				new Vector3( 0.5f,  0.5f, 0f),
				new Vector3(-0.5f,  0.5f, 0f),
			});
			m.SetIndices(new[] { 0, 1, 2, 0, 2, 3 }, MeshTopology.Triangles, 0);
			m.bounds = new Bounds(Vector3.zero, Vector3.one);
			m.UploadMeshData(markNoLongerReadable: true);
			return m;
		}
		private static Mesh _BuildUnitCapsuleMesh()
		{
			Mesh m = new Mesh { name = "PKFx_ProceduralGPU_Capsule" };
			m.SetVertices(new[] {
				new Vector3(-0.5f, -0.5f,  0f), // 0 BL
				new Vector3( 0.5f, -0.5f,  0f), // 1 BR
				new Vector3( 0.5f,  0.5f,  0f), // 2 TR
				new Vector3(-0.5f,  0.5f,  0f), // 3 TL
				new Vector3( 0.0f,  0.5f,  1f), // 4 top cap (along +upVec)
				new Vector3( 0.0f, -0.5f, -1f), // 5 bottom cap (along -upVec)
			});
			m.SetIndices(new[] {
				4, 3, 2,
				2, 3, 0,
				2, 0, 1,
				1, 0, 5,
			}, MeshTopology.Triangles, 0);
			m.bounds = new Bounds(Vector3.zero, new Vector3(1f, 3f, 1f));
			m.UploadMeshData(markNoLongerReadable: true);
			return m;
		}
	}
}
