//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL. All Rights Reserved.
// https://www.popcornfx.com/terms-and-conditions/
//----------------------------------------------------------------------------

using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using UnityEngine;
using UnityEngine.Rendering;

namespace PopcornFX
{
	[DisallowMultipleComponent]
	public class PKFxProceduralMeshRendererGPU : MonoBehaviour
	{
		private static readonly int kId_ParticleSOA		= Shader.PropertyToID("_PKFxParticleSOA");
		private static readonly int kId_Slots			= Shader.PropertyToID("_PKFxSlots");
		private static readonly int kId_SlotCount		= Shader.PropertyToID("_PKFxSlotCount");
		private static readonly int kId_MeshTransform	= Shader.PropertyToID("_PKFxMeshTransform");

		[SerializeField]
		private Bounds			m_Bounds = new Bounds(Vector3.zero, Vector3.one * 1000.0f);

		private int				m_GUID = -1;
		[SerializeField]
		private Material		m_Material;

		private PKFxMeshInstancesRenderer.MeshToDraw[]	m_Meshes;
		public PKFxMeshInstancesRenderer.MeshToDraw[]	Meshes { get { return m_Meshes; } }

		// Every medium the frame collector batched into this renderer lives in one SOA buffer, one
		private ComputeBuffer	m_ParticleSOABuffer;	// sim output SOA, every slot end to end
		private ComputeBuffer	m_SlotTable;			// one SFieldOffsets per slot
		private GraphicsBuffer	m_DrawIndirectArgs;		// one IndirectDrawIndexedArgs per (submesh, slot), submesh-major
		private MaterialPropertyBlock	m_PropertyBlock;
		private int				m_SlotCount;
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
		private readonly List<SRetiredBuffer> m_RetiredBuffers = new List<SRetiredBuffer>();

		//----------------------------------------------------------------------------

		public int		GUID	{ get { return m_GUID; } }
		public Bounds	Bounds	{ get { return m_Bounds; } set { m_Bounds = value; } }

		public void Init(int guid, Material mat, PKFxMeshInstancesRenderer.MeshToDraw[] meshes, bool castShadows)
		{
			m_GUID = guid;
			m_Material = mat;
			m_CastShadows = castShadows;
			m_Meshes = meshes;
			m_PropertyBlock = new MaterialPropertyBlock();
			m_Ready = false;

			if (m_Meshes == null || m_Meshes.Length == 0)
				Debug.LogError("PopcornFX: PKFxProceduralMeshRendererGPU.Init: no mesh to draw for renderer " + guid);
		}

		//----------------------------------------------------------------------------

		// One call per layout, not per slot: the batch shares a single set of buffers.
		public void ConfigureLayout(int		slotCount,
									int		totalSOAByteSize,
									out IntPtr outParticleSOA,
									out IntPtr outSlotTable,
									out IntPtr outIndirectArgs)
		{
			outParticleSOA = IntPtr.Zero;
			outSlotTable = IntPtr.Zero;
			outIndirectArgs = IntPtr.Zero;

			if (m_Meshes == null || m_Meshes.Length == 0)
				return;
			if (slotCount <= 0 || totalSOAByteSize <= 0)
				return;

			m_Ready = false;
			_FlushRetiredBuffers(false);

			_RetireBuffer(ref m_ParticleSOABuffer);
			_RetireBuffer(ref m_SlotTable);
			_RetireBuffer(ref m_DrawIndirectArgs);

			m_SlotCount = slotCount;

			// Raw byte-addressed: the shader decodes each semantic by offset. Rounded up because the
			// per-medium stride carries no 4-byte alignment guarantee.
			m_ParticleSOABuffer = new ComputeBuffer((totalSOAByteSize + 3) / 4, 4, ComputeBufferType.Raw);
			m_SlotTable = new ComputeBuffer(slotCount, Marshal.SizeOf<PKFxProceduralRendererGPU.SFieldOffsets>(), ComputeBufferType.Structured);

			int											setCount = m_Meshes.Length;
			GraphicsBuffer.IndirectDrawIndexedArgs[]	seed = new GraphicsBuffer.IndirectDrawIndexedArgs[setCount * slotCount];
			for (int i = 0; i < setCount; ++i)
			{
				Mesh	mesh = m_Meshes[i].m_Mesh;
				int		submesh = m_Meshes[i].m_SubMeshId;
				for (int slot = 0; slot < slotCount; ++slot)
				{
					int	idx = i * slotCount + slot;
					seed[idx].indexCountPerInstance	= mesh != null ? mesh.GetIndexCount(submesh) : 0u;
					seed[idx].startIndex			= mesh != null ? mesh.GetIndexStart(submesh) : 0u;
					seed[idx].baseVertexIndex		= mesh != null ? (uint)mesh.GetBaseVertex(submesh) : 0u;
				}
			}
			m_DrawIndirectArgs = new GraphicsBuffer(GraphicsBuffer.Target.IndirectArguments, seed.Length, GraphicsBuffer.IndirectDrawIndexedArgs.size);
			m_DrawIndirectArgs.SetData(seed);

			outParticleSOA	= m_ParticleSOABuffer	!= null ? m_ParticleSOABuffer.GetNativeBufferPtr()	: IntPtr.Zero;
			outSlotTable	= m_SlotTable			!= null ? m_SlotTable.GetNativeBufferPtr()			: IntPtr.Zero;
			outIndirectArgs	= m_DrawIndirectArgs	!= null ? m_DrawIndirectArgs.GetNativeBufferPtr()	: IntPtr.Zero;

			m_Ready = (m_Material != null) && (m_DrawIndirectArgs != null) &&
					  (m_ParticleSOABuffer != null) && (m_SlotTable != null);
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
		private void _ReleaseSlotBuffers()
		{
			_ReleaseNow(ref m_ParticleSOABuffer);
			_ReleaseNow(ref m_SlotTable);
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

			_ReleaseSlotBuffers();
			_FlushRetiredBuffers(true);
			_ReleaseNow(ref m_DrawIndirectArgs);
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

			// On the property block rather than the material: submeshes share one generated material.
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
			for (int i = 0; i < m_Meshes.Length; ++i)
			{
				Mesh	mesh = m_Meshes[i].m_Mesh;
				if (mesh == null)
					continue;

				// Per submesh, so it cannot live on the material the submeshes share.
				m_PropertyBlock.SetMatrix(kId_MeshTransform, m_Meshes[i].m_ImportTransform);
				Graphics.RenderMeshIndirect(renderParams, mesh, m_DrawIndirectArgs, m_SlotCount, i * m_SlotCount);
			}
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
	}
}
