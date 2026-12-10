//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL. All Rights Reserved.
// https://www.popcornfx.com/terms-and-conditions/
//----------------------------------------------------------------------------

#include "precompiled.h"
#include "UnityGPUStorageBatch.h"

#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)

#include <pk_render_helpers/include/batches/rh_particle_batch_policy_data.h>
#include <cstddef>
#include <pk_particles/include/ps_stream_to_render.h>
#include <pk_particles/include/ps_gpu_d3d12.h>
#include <pk_particles/include/Storage/GPU/storage_gpu.h>
#include <RuntimeManager.h>
#include <PKUnity_Scene.h>
#include "UnityGraphicsAPI/IUnityGraphicsD3D12.h"

__PK_API_BEGIN
//----------------------------------------------------------------------------

namespace
{
	// The stream fields of SGPUStorageFieldOffsets, walked as one array.
	const u32	kStreamFieldCount = 16;
	PK_STATIC_ASSERT(offsetof(SGPUStorageFieldOffsets, m_EnabledOffset) - offsetof(SGPUStorageFieldOffsets, m_PositionOffset) == (kStreamFieldCount - 1) * sizeof(int));

	const u32	kIndirectArgsPerSet = 5;	// indexCount, instanceCount, indexStart, baseVertex, startInstance

	// One draw command per (args set, slot), set-major: a set is one RenderMeshIndirect call over every slot.
	UINT64	_InstanceCountByteOffset(u32 set, u32 slot, u32 slotCapacity)
	{
		return ((UINT64)(set * slotCapacity + slot) * kIndirectArgsPerSet + 1) * sizeof(u32);
	}

	ID3D12Resource	*_CreateUploadBuffer(ID3D12Device *device, u32 byteSize)
	{
		D3D12_HEAP_PROPERTIES	uploadHeap = {};
		uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;
		D3D12_RESOURCE_DESC		bufDesc = {};
		bufDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		bufDesc.Width = byteSize;
		bufDesc.Height = 1;
		bufDesc.DepthOrArraySize = 1;
		bufDesc.MipLevels = 1;
		bufDesc.SampleDesc.Count = 1;
		bufDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

		ID3D12Resource	*resource = null;
		if (FAILED(device->CreateCommittedResource(	&uploadHeap, D3D12_HEAP_FLAG_NONE, &bufDesc,
													D3D12_RESOURCE_STATE_GENERIC_READ, null,
													IID_PPV_ARGS(&resource))))
			return null;
		return resource;
	}

	u32		_StreamExtent(const CParticleStreamToRender_D3D12 *stream, u32 srcOffset)
	{
		u32		end = (u32)stream->StreamBuffer().m_ByteSize;
		for (u32 i = 0; i < stream->StreamsCount(); ++i)
		{
			const CGuid	offset = stream->StreamOffset(CGuid(i));
			if (offset.Valid() && offset.Get() > srcOffset)
				end = PKMin(end, offset.Get());
		}
		return (end > srcOffset) ? end - srcOffset : 0;
	}
}

//----------------------------------------------------------------------------

CUnityD3D12UploadRing::~CUnityD3D12UploadRing()
{
	PK_ASSERT(m_Resource == null);
}

//----------------------------------------------------------------------------

void	CUnityD3D12UploadRing::BeginFrame(IUnityGraphicsD3D12v8 *unityD3D12)
{
	const u64	frameFenceValue = unityD3D12->GetNextFrameFenceValue();
	if (frameFenceValue == m_FrameFenceValue)
		return;
	m_FrameFenceValue = frameFenceValue;
	m_Partition = (m_Partition + 1) % kPartitionCount;
	m_Cursor = 0;

	ID3D12Fence	*fence = unityD3D12->GetFrameFence();
	if (m_Resource != null && (fence == null || fence->GetCompletedValue() < m_PartitionFenceValues[m_Partition]))
		Retire();
	m_PartitionFenceValues[m_Partition] = frameFenceValue;
}

//----------------------------------------------------------------------------

void	*CUnityD3D12UploadRing::Alloc(ID3D12Device *device, u32 byteSize, ID3D12Resource *&outResource, u32 &outOffset)
{
	const u32	alignedSize = Mem::Align<0x10>(byteSize);
	if (m_Resource == null || m_Cursor + alignedSize > m_PartitionSize)
	{
		// Retired rather than released: copies recorded earlier this frame still read it.
		const u32	partitionSize = Mem::Align<0x1000>(PKMax(PKMax(m_PartitionSize * 2, m_Cursor + alignedSize), 0x1000U));
		Retire();
		if (device == null)
			return null;
		m_Resource = _CreateUploadBuffer(device, partitionSize * kPartitionCount);
		if (m_Resource == null)
			return null;
		void		*mapped = null;
		D3D12_RANGE	readRange = { 0, 0 };
		if (FAILED(m_Resource->Map(0, &readRange, &mapped)) || mapped == null)
		{
			m_Resource->Release();
			m_Resource = null;
			return null;
		}
		m_Mapped = static_cast<u8*>(mapped);
		m_PartitionSize = partitionSize;
		m_Cursor = 0;
		Mem::Clear(m_PartitionFenceValues);
		m_PartitionFenceValues[m_Partition] = m_FrameFenceValue;
	}
	outResource = m_Resource;
	outOffset = m_Partition * m_PartitionSize + m_Cursor;
	m_Cursor += alignedSize;
	return m_Mapped + outOffset;
}

//----------------------------------------------------------------------------

void	CUnityD3D12UploadRing::Retire()
{
	if (m_Resource == null)
		return;
	m_Resource->Unmap(0, null);
	CRuntimeManager::Instance().GetScene().RetireD3D12Resource(m_Resource);
	m_Resource = null;
	m_Mapped = null;
	m_PartitionSize = 0;
	m_Cursor = 0;
}

//----------------------------------------------------------------------------

CUnityGPUStorageBatch::~CUnityGPUStorageBatch()
{
	CRuntimeManager::Instance().GetScene().DequeueGPUStorageRecord(this);
	PK_SCOPEDLOCK(m_Lock);
	_ReleasePendingRecord();
	m_UploadRing.Retire();
}

//----------------------------------------------------------------------------

bool	CUnityGPUStorageBatch::_GPUStorageSetup(int managedRendererGUID, u32 indirectArgsSetCount)
{
	m_ManagedRendererGUID = managedRendererGUID;
	m_IndirectArgsSetCount = PKMax(indirectArgsSetCount, 1U);
	if (m_ManagedRendererGUID < 0)
		return false;

	CRuntimeManager::Instance().GetScene().RegisterGPUStorageBatch(this);
	return true;
}

//----------------------------------------------------------------------------

void	CUnityGPUStorageBatch::_ResolveBatchConstants(const Drawers::SBase_DrawRequest *firstDr, SBatchConstants &outConstants) const
{
	(void)firstDr;
	outConstants = SBatchConstants();
}

//----------------------------------------------------------------------------

int		CUnityGPUStorageBatch::_FieldStream(const CParticleStreamToRender_D3D12 *stream, CGuid streamId)
{
	if (!streamId.Valid() || streamId.Get() >= stream->StreamsCount())
		return -1;
	return (int)streamId.Get();
}

//----------------------------------------------------------------------------

int		CUnityGPUStorageBatch::_FieldStream(const CParticleStreamToRender_D3D12 *stream, CGuid streamId, CGuid fallbackStreamId)
{
	const int	field = _FieldStream(stream, streamId);
	return (field >= 0) ? field : _FieldStream(stream, fallbackStreamId);
}

//----------------------------------------------------------------------------

bool	CUnityGPUStorageBatch::_StreamIsFloat3(const CParticleStreamToRender_D3D12 *stream, CGuid streamId)
{
	const int	field = _FieldStream(stream, streamId);
	return field >= 0 && stream->StreamDef((u32)field).m_Type == BaseType_Float3;
}

//----------------------------------------------------------------------------

void	CUnityGPUStorageBatch::MainThreadConfigureIFN()
{
	PK_ASSERT(CCurrentThread::IsMainThread());

	if (m_ManagedRendererGUID < 0)
		return;

	SGPUStorageBufferDesc	desc;
	{
		PK_SCOPEDLOCK(m_Lock);
		if (!m_HasPendingConfig)
			return;
		desc = m_PendingDesc;
		m_HasPendingConfig = false;
	}

	if (::OnConfigureGPUStorageBuffers(m_ManagedRendererGUID, &desc) == ManagedBool_False)
	{
		CLog::Log(PK_ERROR, "CUnityGPUStorageBatch::MainThreadConfigureIFN: managed ConfigureLayout failed for batch %d", m_ManagedRendererGUID);
		return;
	}

	SConfiguredBuffers	configured;
	configured.m_SOAResource			= reinterpret_cast<ID3D12Resource*>(desc.m_SOAResource);
	configured.m_SlotTableResource		= reinterpret_cast<ID3D12Resource*>(desc.m_SlotTableResource);
	configured.m_IndirectArgsResource	= reinterpret_cast<ID3D12Resource*>(desc.m_IndirectArgsResource);
	configured.m_AtlasInfoResource		= reinterpret_cast<ID3D12Resource*>(desc.m_AtlasInfoResource);
	configured.m_BillboardInfoResource	= reinterpret_cast<ID3D12Resource*>(desc.m_BillboardInfoResource);
	configured.m_SOAByteSize			= (u32)PKMax(desc.m_TotalSOAByteSize, 0);
	configured.m_SlotCapacity			= (u32)PKMax(desc.m_SlotCount, 0);
	configured.m_AtlasInfoCount			= (configured.m_AtlasInfoResource != null) ? (u32)PKMax(desc.m_AtlasInfoCount, 0) : 0;
	configured.m_BillboardInfoCount		= (configured.m_BillboardInfoResource != null) ? (u32)PKMax(desc.m_BillboardInfoCount, 0) : 0;

	// Keep whatever is already live rather than blanking the batch on a bad allocation.
	if (configured.m_SOAResource == null ||
		configured.m_SlotTableResource == null ||
		configured.m_IndirectArgsResource == null)
	{
		CLog::Log(PK_ERROR, "CUnityGPUStorageBatch::MainThreadConfigureIFN: managed side returned a null ID3D12Resource* for batch %d", m_ManagedRendererGUID);
		return;
	}
	configured.m_Configured = true;

	PK_SCOPEDLOCK(m_Lock);
	configured.m_Generation = ++m_GenerationCounter;
	m_Configured = configured;
}

//----------------------------------------------------------------------------

void	CUnityGPUStorageBatch::InvalidateConfiguredBuffers()
{
	PK_SCOPEDLOCK(m_Lock);
	m_Configured = SConfiguredBuffers();
	m_HasPendingConfig = false;
}

//----------------------------------------------------------------------------

void	CUnityGPUStorageBatch::_GPUStorageDestroy()
{
	CRuntimeManager	&manager = CRuntimeManager::Instance();

	manager.GetScene().UnregisterGPUStorageBatch(this);
	InvalidateConfiguredBuffers();
	manager.GetScene().DequeueGPUStorageRecord(this);
	{
		PK_SCOPEDLOCK(m_Lock);
		_ReleasePendingRecord();
		m_UploadRing.Retire();
	}

	if (m_ManagedRendererGUID >= 0)
	{
		manager.OnSetRendererActive(m_ManagedRendererGUID, ManagedBool_False);
		m_ManagedRendererGUID = -1;
	}
}

//----------------------------------------------------------------------------

void	CUnityGPUStorageBatch::_OnRenderMediumActiveStateChanged(CParticleRenderMedium *renderMedium, bool active)
{
	(void)renderMedium;
	if (m_ManagedRendererGUID >= 0)
		CRuntimeManager::Instance().OnSetRendererActive(m_ManagedRendererGUID, active ? ManagedBool_True : ManagedBool_False);
}

//----------------------------------------------------------------------------

void	CUnityGPUStorageBatch::_PushBoundsIFN(const CAABB &batchBBox, bool batchIsEmpty)
{
	if (m_ManagedRendererGUID < 0)
		return;

	const bool	boundsKnown = batchBBox != CAABB::DEGENERATED;
	if (batchBBox == m_LastPushedBBox || !(boundsKnown || batchIsEmpty))
		return;

	SUpdateRendererBounds	bounds;
	if (boundsKnown)
	{
		bounds.m_Min = batchBBox.Min();
		bounds.m_Max = batchBBox.Max();
	}
	else
	{
		bounds.m_Min = CFloat3::ZERO;
		bounds.m_Max = CFloat3::ZERO;
	}
	CRuntimeManager::Instance().OnUpdateRendererBounds(m_ManagedRendererGUID, &bounds);
	m_LastPushedBBox = batchBBox;
}

//----------------------------------------------------------------------------

bool	CUnityGPUStorageBatch::_Upload(	ID3D12Device *device, IUnityGraphicsD3D12v8 *unityD3D12, ID3D12GraphicsCommandList *cmdList,
										ID3D12Resource *dst, u32 dstOffset, const void *src, u32 byteSize, u32 dstState)
{
	if (dst == null || src == null || byteSize == 0)
		return false;

	ID3D12Resource	*uploadResource = null;
	u32				uploadOffset = 0;
	void			*uploadData = m_UploadRing.Alloc(device, byteSize, uploadResource, uploadOffset);
	if (uploadData == null)
		return false;
	Mem::Copy(uploadData, src, byteSize);

	unityD3D12->RequestResourceState(dst, D3D12_RESOURCE_STATE_COPY_DEST);
	cmdList->CopyBufferRegion(dst, dstOffset, uploadResource, uploadOffset, byteSize);
	unityD3D12->RequestResourceState(dst, static_cast<D3D12_RESOURCE_STATES>(dstState));
	return true;
}

//----------------------------------------------------------------------------

// Caller holds m_Lock
void	CUnityGPUStorageBatch::_ClearArgs(const SConfiguredBuffers &buffers, IUnityGraphicsD3D12v8 *unityD3D12, ID3D12GraphicsCommandList *cmdList, u32 fromSlot)
{
	if (m_ArgsLiveSlotCount <= fromSlot)
		return;

	ID3D12Resource	*uploadResource = null;
	u32				uploadOffset = 0;
	void			*uploadData = m_UploadRing.Alloc(CRuntimeManager::Instance().GetDeviceD3D12(), sizeof(u32), uploadResource, uploadOffset);
	if (uploadData == null)
		return;
	*static_cast<u32*>(uploadData) = 0;
	unityD3D12->RequestResourceState(buffers.m_IndirectArgsResource, D3D12_RESOURCE_STATE_COPY_DEST);
	for (u32 set = 0; set < m_IndirectArgsSetCount; ++set)
	{
		for (u32 i = fromSlot; i < m_ArgsLiveSlotCount; ++i)
			cmdList->CopyBufferRegion(buffers.m_IndirectArgsResource, _InstanceCountByteOffset(set, i, buffers.m_SlotCapacity), uploadResource, uploadOffset, sizeof(u32));
	}
	unityD3D12->RequestResourceState(buffers.m_IndirectArgsResource, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
	m_ArgsLiveSlotCount = fromSlot;
}

//----------------------------------------------------------------------------

bool	CUnityGPUStorageBatch::_PackSlot(	const Drawers::SBase_DrawRequest		*dr,
											const CParticleStreamToRender_D3D12		*stream,
											u32										soaCursor,
											SGPUStorageFieldOffsets					&outFields,
											SSlot									&outSlot,
											u32										&outByteSize) const
{
	const SParticleStreamDef	*streamDef = stream->GetStreamDef();
	if (stream->StreamSizeEst() == 0 || streamDef == null || stream->StreamBuffer().m_Resource == null || stream->StreamSizeBuf().m_Resource == null)
		return false;

	// Zero-init: the struct's padding is uploaded verbatim into a Unity buffer.
	outFields = SGPUStorageFieldOffsets();
	if (!_ResolveFieldStreams(dr, stream, outFields) || outFields.m_PositionOffset < 0)
		return false;

	u32		budget = stream->StreamSizeEst();
	int		*fields = &outFields.m_PositionOffset;
	for (u32 i = 0; i < kStreamFieldCount; ++i)
	{
		if (fields[i] < 0)
			continue;
		const CGuid	srcOffset = stream->StreamOffset(CGuid(fields[i]));
		if (!srcOffset.Valid())
		{
			fields[i] = -1;
			continue;
		}
		const u32	elementSize = Storage_StreamElementByteSize(*streamDef, (u32)fields[i]);
		if (elementSize == 0)
			return false;
		budget = PKMin(budget, _StreamExtent(stream, srcOffset.Get()) / elementSize);
	}
	if (budget == 0)
		return false;

	outSlot.m_SrcResource = stream->StreamBuffer().m_Resource;
	outSlot.m_SrcByteOffset = stream->StreamBuffer().m_ByteOffset;
	outSlot.m_SizeResource = stream->StreamSizeBuf().m_Resource;
	outSlot.m_SizeByteOffset = stream->StreamSizeBuf().m_ByteOffset;
	outSlot.m_StreamCount = 0;

	u32		cursor = soaCursor;
	u32		particleBytes = 0;
	for (u32 i = 0; i < kStreamFieldCount; ++i)
	{
		if (fields[i] < 0)
			continue;
		const CGuid	srcOffset = stream->StreamOffset(CGuid(fields[i]));

		u32		s = 0;
		while (s < outSlot.m_StreamCount && outSlot.m_Streams[s].m_SrcOffset != srcOffset.Get())
			++s;
		if (s == outSlot.m_StreamCount)
		{
			PK_ASSERT(outSlot.m_StreamCount < kMaxSlotStreams);
			const u32	elementSize = Storage_StreamElementByteSize(*streamDef, (u32)fields[i]);
			SSlotStream	&slotStream = outSlot.m_Streams[outSlot.m_StreamCount++];
			slotStream.m_SrcOffset = srcOffset.Get();
			slotStream.m_DstOffset = cursor;
			slotStream.m_ByteSize = budget * elementSize;
			cursor = Mem::Align<0x10>(cursor + slotStream.m_ByteSize);
			particleBytes += elementSize;
		}
		fields[i] = (int)outSlot.m_Streams[s].m_DstOffset;
	}
	outFields.m_ParticleStrideBytes = (int)particleBytes;
	outFields.m_ParticleCount = (int)budget;
	outByteSize = cursor - soaCursor;
	return true;
}

//----------------------------------------------------------------------------

// Caller holds m_Lock
void	CUnityGPUStorageBatch::_RequestConfigIFN(const SConfiguredBuffers &current, u32 soaByteSize, u32 slotCount, const SBatchConstants &constants)
{
	const u32	atlasInfoCount = (constants.m_Atlas != null) ? constants.m_Atlas->m_RectsFp32.Count() : 0;
	const u32	billboardInfoCount = constants.m_HasBillboardInfo ? 1 : 0;

	if (current.m_Configured &&
		soaByteSize <= current.m_SOAByteSize &&
		slotCount <= current.m_SlotCapacity &&
		atlasInfoCount == current.m_AtlasInfoCount &&
		billboardInfoCount == current.m_BillboardInfoCount)
		return;

	// Headroom, so an emitter ramping up reallocates a handful of times rather than every frame.
	SGPUStorageBufferDesc	desc = {};
	desc.m_SlotCount = (int)PKMax(PKMax(current.m_SlotCapacity, 4U), IntegerTools::NextOrEqualPowerOfTwo(slotCount));
	desc.m_TotalSOAByteSize = (int)PKMax(current.m_SOAByteSize, Mem::Align<0x10000>(PKMax(soaByteSize + soaByteSize / 2, 1U)));
	desc.m_AtlasInfoCount = (int)atlasInfoCount;
	desc.m_BillboardInfoCount = (int)billboardInfoCount;

	m_PendingDesc = desc;
	m_HasPendingConfig = true;
}

//----------------------------------------------------------------------------

bool	CUnityGPUStorageBatch::_GPUStorageEmitDrawCall(const SDrawCallDesc &toEmit)
{
	TMemoryView<const Drawers::SBase_DrawRequest * const>	drs = toEmit.m_DrawRequests;

	const Drawers::SBase_DrawRequest	*firstDr = null;
	CAABB								batchBBox = CAABB::DEGENERATED;
	for (u32 i = 0; i < drs.Count(); ++i)
	{
		const Drawers::SBase_DrawRequest	*dr = drs[i];
		if (dr == null || !dr->Valid() || !dr->GPUStorage() || dr->StreamToRender_GPU() == null)
			continue;
		if (firstDr == null)
			firstDr = dr;
		batchBBox.Add(dr->BBox());
	}
	if (firstDr == null)
		return true;

	_PushBoundsIFN(batchBBox, firstDr->RenderedParticleCount() == 0);

	SBatchConstants		constants;
	_ResolveBatchConstants(firstDr, constants);

	// Possibly on the game thread, without a Unity command list: RenderThreadRecordIFN records
	bool		queued = false;
	const bool	prepared = _PrepareMirror(drs, constants, queued);
	if (queued)
		CRuntimeManager::Instance().GetScene().QueueGPUStorageRecord(this);
	return prepared;
}

//----------------------------------------------------------------------------

bool	CUnityGPUStorageBatch::_PrepareMirror(TMemoryView<const Drawers::SBase_DrawRequest * const> drs, const SBatchConstants &constants, bool &outQueued)
{
	PK_SCOPEDLOCK(m_Lock);
	const SConfiguredBuffers	&buffers = m_Configured;

	_ReleasePendingRecord();

	// Every medium of the batch is repacked each frame: the slots that do not fit the Unity buffers wait
	// for the main thread to grow them, the others keep being drawn.
	m_SlotTable.Clear();
	m_Slots.Clear();
	u32		soaCursor = 0;
	u32		neededSOAByteSize = 0;
	u32		neededSlotCount = 0;
	for (u32 i = 0; i < drs.Count(); ++i)
	{
		const Drawers::SBase_DrawRequest	*dr = drs[i];
		if (dr == null || !dr->Valid() || !dr->GPUStorage() || dr->StreamToRender_GPU() == null)
			continue;

		const CParticleStreamToRender_D3D12	*stream = static_cast<const CParticleStreamToRender_D3D12*>(dr->StreamToRender_GPU());
		SGPUStorageFieldOffsets				fields;
		SSlot								slot;
		u32									slotByteSize = 0;
		if (!_PackSlot(dr, stream, soaCursor, fields, slot, slotByteSize))
			continue;

		neededSOAByteSize += slotByteSize;
		++neededSlotCount;
		if (!buffers.m_Configured ||
			m_Slots.Count() >= buffers.m_SlotCapacity ||
			soaCursor + slotByteSize > buffers.m_SOAByteSize)
			continue;

		if (!PK_VERIFY(m_SlotTable.PushBack(fields).Valid()) ||
			!PK_VERIFY(m_Slots.PushBack(slot).Valid()))
		{
			m_SlotTable.Clear();
			m_Slots.Clear();
			return false;
		}
		soaCursor += slotByteSize;
	}

	_RequestConfigIFN(buffers, neededSOAByteSize, neededSlotCount, constants);
	if (!buffers.m_Configured)
		return true;

	// Held until the frame fence: the recorded copies run after the collected frame releases its stream buffers
	CRuntimeManager	&manager = CRuntimeManager::Instance();
	CPKFXScene::ED3D12TaskQueue	taskQueue = CPKFXScene::D3D12TaskQueue_Particles;
	m_PendingMirrorDeferred = manager.GetScene().IsGPUStorageMirrorDeferred(taskQueue);
	m_LastMirrorDeferred = m_PendingMirrorDeferred;
	m_PendingTaskQueue = taskQueue;
	m_SourceResourcesHeld = true;
	// After the update fence: this frame's sim tasks are all enqueued
	m_PendingTaskMark = m_PendingMirrorDeferred ? manager.GetScene().D3D12_EnqueuedTaskMark(taskQueue) : 0;
	for (const SSlot &slot : m_Slots)
	{
		ID3D12Resource	*resources[2] = { slot.m_SrcResource, slot.m_SizeResource };
		for (ID3D12Resource *resource : resources)
		{
			if (m_SourceResources.Contains(resource))
				continue;
			if (!PK_VERIFY(m_SourceResources.PushBack(resource).Valid()))
			{
				_ReleasePendingRecord();
				return false;
			}
			if (m_SourceResourcesHeld)
				resource->AddRef();
		}
	}

	m_PendingConstants = constants;
	m_PendingSOAByteSize = soaCursor;
	m_HasPendingRecord = true;
	outQueued = true;
	return true;
}

//----------------------------------------------------------------------------

// Caller holds m_Lock
void	CUnityGPUStorageBatch::_ReleasePendingRecord()
{
	if (m_SourceResourcesHeld)
	{
		CPKFXScene	&scene = CRuntimeManager::Instance().GetScene();
		for (ID3D12Resource *resource : m_SourceResources)
			scene.RetireD3D12Resource(resource);
		m_SourceResourcesHeld = false;
	}
	m_SourceResources.Clear();
	m_PendingConstants = SBatchConstants();
	m_PendingSOAByteSize = 0;
	m_PendingMirrorDeferred = false;
	m_PendingTaskQueue = 0;
	m_PendingTaskMark = 0;
	m_HasPendingRecord = false;
}

//----------------------------------------------------------------------------

bool	CUnityGPUStorageBatch::PendingMirrorTaskMark(u32 &outTaskQueue, u64 &outTaskMark)
{
	PK_SCOPEDLOCK(m_Lock);
	if (!m_HasPendingRecord || !m_PendingMirrorDeferred)
		return false;
	outTaskQueue = m_PendingTaskQueue;
	outTaskMark = m_PendingTaskMark;
	return true;
}

//----------------------------------------------------------------------------

bool	CUnityGPUStorageBatch::RenderThreadRecordIFN(TMemoryView<const u64> submittedTaskMarks)
{
	PK_SCOPEDLOCK(m_Lock);
	if (!m_HasPendingRecord)
		return false;
	if (m_PendingMirrorDeferred && PK_VERIFY(m_PendingTaskQueue < submittedTaskMarks.Count()))
	{
		const u64	submittedTaskMark = submittedTaskMarks[m_PendingTaskQueue];
		// Re-prepared after the submit bound was chosen
		if (m_PendingTaskMark > submittedTaskMark)
			return true;
		if (m_PendingTaskMark < submittedTaskMark)
		{
			_ReleasePendingRecord();
			return false;
		}
	}

	// Configured buffers only grow: prepared offsets stay valid while they fit
	const SConfiguredBuffers	&buffers = m_Configured;
	if (buffers.m_Configured &&
		m_Slots.Count() <= buffers.m_SlotCapacity &&
		m_PendingSOAByteSize <= buffers.m_SOAByteSize)
	{
		IUnityGraphicsD3D12v8				*unityD3D12 = CRuntimeManager::Instance().GetUnityGraphicsD3D12();
		UnityGraphicsD3D12RecordingState	recordingState = {};
		if (PK_VERIFY(unityD3D12 != null) &&
			unityD3D12->CommandRecordingState(&recordingState) &&
			recordingState.commandList != null)
			_Record(buffers, unityD3D12, recordingState.commandList);
		else
			CLog::Log(PK_WARN, "CUnityGPUStorageBatch::RenderThreadRecordIFN: no active Unity D3D12 command list this frame");
	}
	_ReleasePendingRecord();
	return false;
}

//----------------------------------------------------------------------------

void	CUnityGPUStorageBatch::DropPendingRecord()
{
	PK_SCOPEDLOCK(m_Lock);
	_ReleasePendingRecord();
}

//----------------------------------------------------------------------------

// Caller holds m_Lock
bool	CUnityGPUStorageBatch::_Record(const SConfiguredBuffers &buffers, IUnityGraphicsD3D12v8 *unityD3D12, ID3D12GraphicsCommandList *cmdList)
{
	const SBatchConstants	&constants = m_PendingConstants;
	ID3D12Device			*device = CRuntimeManager::Instance().GetDeviceD3D12();

	m_UploadRing.BeginFrame(unityD3D12);
	const bool	newConfig = buffers.m_Generation != m_UploadedGeneration;
	const u32	srvState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;

	const u32	usedSlotCount = m_SlotTable.Count();
	if (!PK_VERIFY(m_SlotTable.Resize(buffers.m_SlotCapacity)))
		return false;
	for (u32 i = usedSlotCount; i < buffers.m_SlotCapacity; ++i)
	{
		SGPUStorageFieldOffsets	&unused = m_SlotTable[i];
		unused = SGPUStorageFieldOffsets();
		int	*fields = &unused.m_PositionOffset;
		for (u32 f = 0; f < kStreamFieldCount; ++f)
			fields[f] = -1;
	}

	const u32	slotTableByteSize = m_SlotTable.Count() * (u32)sizeof(SGPUStorageFieldOffsets);
	if (newConfig ||
		m_UploadedSlotTable.Count() != m_SlotTable.Count() ||
		memcmp(m_UploadedSlotTable.RawDataPointer(), m_SlotTable.RawDataPointer(), slotTableByteSize) != 0)
	{
		if (_Upload(device, unityD3D12, cmdList, buffers.m_SlotTableResource, 0, m_SlotTable.RawDataPointer(), slotTableByteSize, srvState) &&
			PK_VERIFY(m_UploadedSlotTable.Resize(m_SlotTable.Count())))
			Mem::Copy(m_UploadedSlotTable.RawDataPointer(), m_SlotTable.RawDataPointer(), slotTableByteSize);
		else
			m_UploadedSlotTable.Clear();
	}

	if (newConfig)
		m_ArgsLiveSlotCount = 0;
	_ClearArgs(buffers, unityD3D12, cmdList, usedSlotCount);

	if (constants.m_HasBillboardInfo && buffers.m_BillboardInfoCount > 0)
	{
		u32	info[2] = { constants.m_BillboardInfoFlags, 0 };
		Mem::Copy(&info[1], &constants.m_NormalBendingFactor, sizeof(u32));
		if ((newConfig || memcmp(info, m_UploadedBillboardInfo, sizeof(info)) != 0) &&
			_Upload(device, unityD3D12, cmdList, buffers.m_BillboardInfoResource, 0, info, sizeof(info), srvState))
			Mem::Copy(m_UploadedBillboardInfo, info, sizeof(info));
	}

	if (constants.m_Atlas != null && buffers.m_AtlasInfoCount > 0 &&
		(newConfig || constants.m_Atlas != m_UploadedAtlas))
	{
		const u32	rectCount = PKMin(constants.m_Atlas->m_RectsFp32.Count(), buffers.m_AtlasInfoCount);
		if (_Upload(device, unityD3D12, cmdList, buffers.m_AtlasInfoResource, 0, constants.m_Atlas->m_RectsFp32.RawDataPointer(), rectCount * 16u, srvState))
			m_UploadedAtlas = constants.m_Atlas;
	}

	m_UploadedGeneration = buffers.m_Generation;

	if (m_Slots.Empty())
		return true;

	GPU_D3D12::CTransitionBarrier	barrier(m_SourceResources.Count());
	for (ID3D12Resource *resource : m_SourceResources)
		barrier.AddBarrier(resource, PK_BUFFER_GPU_D3D12_DEFAULT_STATE, D3D12_RESOURCE_STATE_COPY_SOURCE);
	barrier.ExecuteBarrier(cmdList);
	barrier.Clear();

	unityD3D12->RequestResourceState(buffers.m_SOAResource, D3D12_RESOURCE_STATE_COPY_DEST);
	unityD3D12->RequestResourceState(buffers.m_IndirectArgsResource, D3D12_RESOURCE_STATE_COPY_DEST);

	for (u32 i = 0; i < m_Slots.Count(); ++i)
	{
		const SSlot	&slot = m_Slots[i];
		for (u32 s = 0; s < slot.m_StreamCount; ++s)
		{
			const SSlotStream	&slotStream = slot.m_Streams[s];
			cmdList->CopyBufferRegion(	buffers.m_SOAResource, slotStream.m_DstOffset,
										slot.m_SrcResource, slot.m_SrcByteOffset + slotStream.m_SrcOffset,
										slotStream.m_ByteSize);
		}
		for (u32 set = 0; set < m_IndirectArgsSetCount; ++set)
		{
			cmdList->CopyBufferRegion(	buffers.m_IndirectArgsResource, _InstanceCountByteOffset(set, i, buffers.m_SlotCapacity),
										slot.m_SizeResource, slot.m_SizeByteOffset,
										sizeof(u32));
		}
	}
	m_ArgsLiveSlotCount = PKMax(m_ArgsLiveSlotCount, m_Slots.Count());

	// Back to the SDK default state for its next passes
	for (ID3D12Resource *resource : m_SourceResources)
		barrier.AddBarrier(resource, D3D12_RESOURCE_STATE_COPY_SOURCE, PK_BUFFER_GPU_D3D12_DEFAULT_STATE);
	barrier.ExecuteBarrier(cmdList);

	// Request, not Notify: the copies left both buffers in COPY_DEST, Unity must add the barrier before the draw
	unityD3D12->RequestResourceState(buffers.m_SOAResource, static_cast<D3D12_RESOURCE_STATES>(srvState | D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER));
	unityD3D12->RequestResourceState(buffers.m_IndirectArgsResource, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
	return true;
}

//----------------------------------------------------------------------------

void	CUnityGPUStorageBatch::RenderThreadClearIFN()
{
	PK_SCOPEDLOCK(m_Lock);
	// Mirrors prepared on the game thread are only re-emitted on update frames
	if (m_HasPendingRecord || m_LastMirrorDeferred || m_ArgsLiveSlotCount == 0 || !m_Configured.m_Configured)
		return;

	IUnityGraphicsD3D12v8				*unityD3D12 = CRuntimeManager::Instance().GetUnityGraphicsD3D12();
	UnityGraphicsD3D12RecordingState	recordingState = {};
	if (unityD3D12 == null || !unityD3D12->CommandRecordingState(&recordingState) || recordingState.commandList == null)
		return;
	m_UploadRing.BeginFrame(unityD3D12);
	_ClearArgs(m_Configured, unityD3D12, recordingState.commandList, 0);
}

//----------------------------------------------------------------------------
__PK_API_END

#endif // (PK_PARTICLES_UPDATER_USE_D3D12 != 0)
