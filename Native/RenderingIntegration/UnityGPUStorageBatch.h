//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL. All Rights Reserved.
// https://www.popcornfx.com/terms-and-conditions/
//----------------------------------------------------------------------------
#pragma once

#include <pk_kernel/include/kr_refptr.h>
#include <pk_render_helpers/include/draw_requests/rh_draw_requests.h>
#include "NativeToManaged.h" // SGPUStorageFieldOffsets, SGPUStorageBufferDesc

#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)

struct	ID3D12Resource;
struct	ID3D12Device;
struct	ID3D12GraphicsCommandList;
struct	IUnityGraphicsD3D12v8;

__PK_API_BEGIN
//----------------------------------------------------------------------------

class	CParticleStreamToRender_D3D12;
class	CParticleRenderMedium;
struct	SDrawCallDesc;
PK_FORWARD_DECLARE(RectangleList);

//----------------------------------------------------------------------------

// A partition is only reused once Unity's frame fence says the GPU is done with it.
class	CUnityD3D12UploadRing
{
public:
	~CUnityD3D12UploadRing();

	void		BeginFrame(IUnityGraphicsD3D12v8 *unityD3D12);
	void		*Alloc(ID3D12Device *device, u32 byteSize, ID3D12Resource *&outResource, u32 &outOffset);
	void		Retire();

private:
	static const u32	kPartitionCount = 3;

	ID3D12Resource		*m_Resource = null;
	u8					*m_Mapped = null;
	u32					m_PartitionSize = 0;
	u32					m_Partition = 0;
	u32					m_Cursor = 0;
	u64					m_FrameFenceValue = 0;
	u64					m_PartitionFenceValues[kPartitionCount] = {};
};

//----------------------------------------------------------------------------

class	CUnityGPUStorageBatch
{
public:
	virtual ~CUnityGPUStorageBatch();

	void			MainThreadConfigureIFN();

	void			InvalidateConfiguredBuffers();

	// RenderThread. Returns true while the mirror waits for a sim not submitted yet
	bool			RenderThreadRecordIFN(TMemoryView<const u64> submittedTaskMarks);
	// RenderThread: not emitted this frame (culled or empty), stop drawing the last mirror
	void			RenderThreadClearIFN();
	void			DropPendingRecord();
	bool			PendingMirrorTaskMark(u32 &outTaskQueue, u64 &outTaskMark);

	int				ManagedRendererGUID() const { return m_ManagedRendererGUID; }

protected:
	struct	SBatchConstants
	{
		PCRectangleList		m_Atlas;
		u32					m_BillboardInfoFlags = 0;	// bits 0..2 = (mode + 1), bit 3 = FlipU && FlipV, bit 4 = AtlasBlending, bit 5 = FlipU
		float				m_NormalBendingFactor = 0.0f;
		bool				m_HasBillboardInfo = false;
	};

	bool			_GPUStorageSetup(int managedRendererGUID, u32 indirectArgsSetCount);
	void			_GPUStorageDestroy();
	bool			_GPUStorageEmitDrawCall(const SDrawCallDesc &toEmit);
	void			_OnRenderMediumActiveStateChanged(CParticleRenderMedium *renderMedium, bool active);

	virtual bool	_ResolveFieldStreams(	const Drawers::SBase_DrawRequest		*dr,
											const CParticleStreamToRender_D3D12		*stream,
											SGPUStorageFieldOffsets					&outFields) const = 0;
	virtual void	_ResolveBatchConstants(const Drawers::SBase_DrawRequest *firstDr, SBatchConstants &outConstants) const;

	static int		_FieldStream(const CParticleStreamToRender_D3D12 *stream, CGuid streamId);
	static int		_FieldStream(const CParticleStreamToRender_D3D12 *stream, CGuid streamId, CGuid fallbackStreamId);
	static bool		_StreamIsFloat3(const CParticleStreamToRender_D3D12 *stream, CGuid streamId);

	int				m_ManagedRendererGUID = -1;

private:
	static const u32	kMaxSlotStreams = 16;

	// Only the streams the shader reads are mirrored, packed end to end in the slot's region.
	struct	SSlotStream
	{
		u32		m_SrcOffset;	// relative to the stream buffer
		u32		m_DstOffset;	// absolute in the shared SOA buffer
		u32		m_ByteSize;
	};

	struct	SSlot
	{
		ID3D12Resource		*m_SrcResource = null;
		u64					m_SrcByteOffset = 0;
		ID3D12Resource		*m_SizeResource = null;	// { LiveCount, DeadCount, 0, 0 }
		u64					m_SizeByteOffset = 0;
		u32					m_StreamCount = 0;
		SSlotStream			m_Streams[kMaxSlotStreams];
	};

	struct	SConfiguredBuffers
	{
		ID3D12Resource		*m_SOAResource = null;
		ID3D12Resource		*m_SlotTableResource = null;
		ID3D12Resource		*m_IndirectArgsResource = null;
		ID3D12Resource		*m_AtlasInfoResource = null;
		ID3D12Resource		*m_BillboardInfoResource = null;
		u32					m_SOAByteSize = 0;
		u32					m_SlotCapacity = 0;
		u32					m_AtlasInfoCount = 0;
		u32					m_BillboardInfoCount = 0;
		u32					m_Generation = 0;
		bool				m_Configured = false;
	};

	bool			_PackSlot(	const Drawers::SBase_DrawRequest		*dr,
								const CParticleStreamToRender_D3D12		*stream,
								u32										soaCursor,
								SGPUStorageFieldOffsets					&outFields,
								SSlot									&outSlot,
								u32										&outByteSize) const;
	void			_RequestConfigIFN(const SConfiguredBuffers &current, u32 soaByteSize, u32 slotCount, const SBatchConstants &constants);
	void			_PushBoundsIFN(const CAABB &batchBBox, bool batchIsEmpty);
	bool			_Upload(ID3D12Device *device, IUnityGraphicsD3D12v8 *unityD3D12, ID3D12GraphicsCommandList *cmdList,
							ID3D12Resource *dst, u32 dstOffset, const void *src, u32 byteSize, u32 dstState);
	bool			_PrepareMirror(TMemoryView<const Drawers::SBase_DrawRequest * const> drs, const SBatchConstants &constants, bool &outQueued);
	bool			_Record(const SConfiguredBuffers &buffers, IUnityGraphicsD3D12v8 *unityD3D12, ID3D12GraphicsCommandList *cmdList);
	void			_ClearArgs(const SConfiguredBuffers &buffers, IUnityGraphicsD3D12v8 *unityD3D12, ID3D12GraphicsCommandList *cmdList, u32 fromSlot);
	void			_ReleasePendingRecord();

	u32									m_IndirectArgsSetCount = 1;

	Threads::CCriticalSection			m_Lock;
	bool								m_HasPendingConfig = false;		// guarded by m_Lock
	SGPUStorageBufferDesc				m_PendingDesc = {};				// guarded by m_Lock
	u32									m_GenerationCounter = 0;		// guarded by m_Lock
	SConfiguredBuffers					m_Configured;					// guarded by m_Lock
	CUnityD3D12UploadRing				m_UploadRing;					// guarded by m_Lock

	// Repacked every frame: a slot's instance budget follows its medium's stream size estimate.
	// Guarded by m_Lock
	TArray<SGPUStorageFieldOffsets>		m_SlotTable;
	TArray<SSlot>						m_Slots;
	TArray<ID3D12Resource*>				m_SourceResources;
	bool								m_SourceResourcesHeld = false;	// AddRef'd until recorded or dropped
	bool								m_PendingMirrorDeferred = false;
	bool								m_LastMirrorDeferred = false;
	u32									m_PendingTaskQueue = 0;			// CPKFXScene::ED3D12TaskQueue
	u64									m_PendingTaskMark = 0;			// CPKFXScene::D3D12_EnqueuedTaskMark() when prepared
	SBatchConstants						m_PendingConstants;
	u32									m_PendingSOAByteSize = 0;
	bool								m_HasPendingRecord = false;
	TArray<SGPUStorageFieldOffsets>		m_UploadedSlotTable;
	u32									m_UploadedGeneration = 0;
	u32									m_ArgsLiveSlotCount = 0;		// slots whose draw commands may hold a non-zero instance count
	PCRectangleList						m_UploadedAtlas;
	u32									m_UploadedBillboardInfo[2] = {};

	CAABB								m_LastPushedBBox = CAABB::DEGENERATED;
};

//----------------------------------------------------------------------------
__PK_API_END

#endif // (PK_PARTICLES_UPDATER_USE_D3D12 != 0)
