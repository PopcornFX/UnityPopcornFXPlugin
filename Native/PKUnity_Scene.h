//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
#pragma once

#include <pk_kernel/include/kr_file_watcher.h>
#include <pk_particles/include/ps_mediums.h>
#include <pk_particles/include/ps_scene.h>
#include <pk_geometrics/include/ge_mesh_resource.h>

#include "RenderingIntegration/FrameCollectorUnityTypes.h"

#include "ManagedToNative.h"
#include "NativeToManaged.h"
#include "DelayedEffectsMethods.h"

#include <pk_particles/include/Updaters/Auto/updater_auto.h>
#include <pk_particles/include/Updaters/D3D12/updater_d3d12.h>
#include <pk_particles/include/Storage/Auto/storage_spatial_auto.h>
#include <pk_kernel/include/kr_threads.h>

class	IRenderAPIData;
struct	SRaycastPack;
struct	ID3D12Resource;

__PK_API_BEGIN
//----------------------------------------------------------------------------

class	CPKFXEffect;
class	CUnityGPUStorageBatch;

//----------------------------------------------------------------------------
//
//	Mesh assets
//
//----------------------------------------------------------------------------

struct	SSceneMeshAssets
{
	TPair<CStringId, u32>		m_Id;
	CString						m_Diffuse;

	SSceneMeshAssets(const CString &diffuse)
		: m_Diffuse(diffuse)
	{
	}

	const SSceneMeshAssets		&operator = (const SSceneMeshAssets &other)
	{
		m_Diffuse = other.m_Diffuse;
		return *this;
	}
};

//----------------------------------------------------------------------------
//
//	particle physical scene interface.
//
//----------------------------------------------------------------------------

enum	ESimulationState
{
	BeforeAnyUpdate,
	ParticlesUpdatingSpawn,
	ParticlesUpdatingEvolve,
};

enum
{
	kGameThreadGenDrawCallsSteps = (1U << Step_LockCollectedFrame) | (1U << Step_InsertInBatches) | (1U << Step_AllocBuffers),
	kRenderThreadGenDrawCallsSteps = kAllStepsMask ^ kGameThreadGenDrawCallsSteps
};

//----------------------------------------------------------------------------

class	CPKFXScene : public CRefCountedObject, public IParticleScene
{
private:
	friend CPKFXEffect;
public:
	enum	EUpdateMode
	{
		UpdateMode_Standard = 0,
		UpdateMode_NoUpdate,
		__MaxUpdateModes
	};

	struct RaycastCommand
	{
		CFloat3		from;
		CFloat3		direction;
		float		distance;
		int			layerMask;
		int			maxHits;
		int			padding;
	};

	struct RaycastHit
	{
		CFloat3			point;
		CFloat3			normal;
		unsigned int	faceID;
		float			distance;
		CFloat2			uv;
		int				collider;
	};

	struct QueryParameters
	{
		int				layerMask = -5;
		int				padding = 0;
		int				queryTriggerInteraction = 0;
		bool			hitBackfaces = false;
		bool			hitMultipleFaces = false;
	};

#if defined(PK_WINDOWS)
#pragma pack(push, 1)
#endif

	struct RaycastCommand6002OrNewer
	{
		CFloat3				from;
		CFloat3				direction;
		u32					padding[2] = { 0, 0 }; //PhysicsScene, split in two u32 to keep the struct 4-aligned
		float				distance;
		QueryParameters		queryParams;
	};

	struct RaycastCommand2022OrNewer
	{
		CFloat3				from;
		CFloat3				direction;
		int					padding = 0; //PhysicsScene
		float				distance;
		QueryParameters		queryParams;
	};

	struct RaycastHit2022OrNewer
	{
		CFloat3			point;
		CFloat3			normal;
		unsigned int	faceID;
		float			distance;
		CFloat2			uv;
		int				collider;
	};

	struct SphereCastCommand
	{
		CFloat3				from;
		float				radius = 0.0f;
		CFloat3				direction;
		float				distance;
		int					layerMask = 0;
		int					maxHit; // Private member
		int					padding = 0; //PhysicsScene
	};

	struct SphereCastHit
	{
		CFloat3			point;
		CFloat3			normal;
		unsigned int	faceID;
		float			distance;
		CFloat2			uv;
		int				collider;
	};

	struct SphereCastCommand2022OrNewer
	{
		CFloat3				from;
		float				radius = 0.0f;
		CFloat3				direction;
		float				distance;
		int					padding = 0; //PhysicsScene
		QueryParameters		queryParams;
	};
	
	struct SphereCastCommand6002OrNewer
	{
		CFloat3				from;
		float				radius = 0.0f;
		CFloat3				direction;
		float				distance;
		u64					padding = 0; //PhysicsScene
		QueryParameters		queryParams;
	};

	struct SphereCastHit2022OrNewer
	{
		CFloat3			point;
		CFloat3			normal;
		unsigned int	faceID;
		float			distance;
		CFloat2			uv;
		int				collider;
	};
	
	struct RaycastHitEntityId
	{
		CFloat3			point;
		CFloat3			normal;
		unsigned int	faceID;
		float			distance;
		CFloat2			uv;
		u64				collider;
	};
	
#if defined(PK_WINDOWS)
#pragma pack(pop)
#endif

	// RaycastCommand6002OrNewer mirrors the managed PhysicsScene handle as two u32 rather than one u64:
	// a u64 would pull the struct alignment to 8 and add 4 bytes of tail padding, which no packing can
	// remove here (gcc drops __attribute__((packed)) on the non-POD CFloat3 / QueryParameters members).
	// Pin the size so a layout change fails the build instead of silently disabling raycast collisions.
	PK_STATIC_ASSERT(sizeof(RaycastCommand6002OrNewer) == sizeof(CFloat3) * 2 + sizeof(u32) * 2 + sizeof(float) + sizeof(QueryParameters));

public:
	CPKFXScene();
	~CPKFXScene();
	const TArray<SUnitySceneView>	&SceneViews() const { return this->m_SceneViews; };
	TArray<SUnitySceneView>&		SceneViewsForUpdate()  { return this->m_SceneViews; };
	EUpdateMode						UpdateMode() const { return m_UpdateMode; }
	CParticleMediumCollection		*GetParticleMediumCollection(bool requiresGameThreadCollect) const;

	// Setup medium collection
	bool						InitializeInstanceIFN(const SPopcornFxSettings *settings);
	bool						UnityAPIDeviceIsInitialized(UnityGfxRenderer deviceType);
	bool						PopcornFXChangeSettings(const SPopcornFxSettings &settings);
	bool						IsMediumCollectionInitialized() const { return m_IsMediumCollectionInitialized; }

	void						TransformAllParticles(const CFloat3 &worldOffset);

	void						ResolveDynamicCollisionsIFN();
	bool						ShouldUpdatePopcorn();

	// Both of those need to be called for the particles to be correctly updated:
	void						SyncPreviousUpdateAndRunDeferredCallsIFN();
	void						LaunchUpdate(float dt);
	// Then build draw-calls:
	void						BuildDrawCalls(const SUnitySceneView &view);

	void						RaiseEventsIFN();
	void						Reset();
	void						HardReset();

	void						UnsetCollisionMesh();
	void						SetCollisionMesh(const PMeshNew &mesh);

	// IParticleScene overrides:
	virtual void								RayTracePacket(	const Colliders::STraceFilter &traceFilter,
																const Colliders::SRayPacket &packet,
																const Colliders::STracePacket &results) override;

	virtual	TMemoryView<const float * const>	GetAudioSpectrum(CStringId channelGroup, u32 &outBaseCount) const override;
	virtual	TMemoryView<const float * const>	GetAudioWaveform(CStringId channelGroup, u32 &outBaseCount) const  override;

	const CUnityFrameCollector					*GetFrameCollector() const { return m_ParticleFrameCollector; }

	bool										GameThread_WaitForUpdateEnd();

	//	RenderHelpers integration
	CRendererBatchDrawer						*NewBatchDrawer(ERendererClass rendererType, const PRendererCacheBase &rendererCache, bool gpuStorage);
	CRendererBatchDrawer						*NewBatchDrawer_GameThread(ERendererClass rendererType, const PRendererCacheBase &rendererCache, bool gpuStorage);
	PRendererCacheBase							NewRendererCache(const PRendererDataBase &renderer, const CParticleDescriptor *particleDesc);

	//GPU Sim
	static bool	_SimDispatchFallbackOnCPU(const CParticleDescriptor *descriptor);

	static bool	MeshRendererNeedsCPUStorage(const SRendererDeclaration &decl);

#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)
	bool		GPUSimEnabled() const { return m_EnableD3D12; }
#else
	bool		GPUSimEnabled() const { return false; }
#endif

	// Best-effort prediction of the SDK's per-layer dispatch, usable at effect preload before any
	// medium exists. It can over-predict: CParticleUpdateManager_Auto still falls back to the CPU
	// updater when the GPU one fails to build. Only use it to skip work that is merely wasted when
	// wrong, never for state a CPU drawer would then need.
	// SimLocationHint_Auto resolves to CPU in updater_auto_manager.cpp, so only an explicit GPU hint counts.
	bool		IsGPUStorageLayer(const CParticleDescriptor *descriptor) const
	{
		return	GPUSimEnabled() &&
				descriptor != null &&
				descriptor->PreferredSimLocation() == SimLocationHint_GPU &&
				!_SimDispatchFallbackOnCPU(descriptor);
	}

	// One sim task queue per medium collection
	enum	ED3D12TaskQueue
	{
		D3D12TaskQueue_Particles = 0,
		D3D12TaskQueue_GameThread,
		__D3D12TaskQueue_Count
	};

	// GPU-storage draw calls emitted in this scope are recorded later, by BuildDrawCalls
	class	CScopedDeferredGPUStorageMirror
	{
	public:
		CScopedDeferredGPUStorageMirror(CPKFXScene &scene, ED3D12TaskQueue simTaskQueue);
		~CScopedDeferredGPUStorageMirror();
	private:
		CPKFXScene	&m_Scene;
	};
	bool	IsGPUStorageMirrorDeferred(ED3D12TaskQueue &outSimTaskQueue) const;

	// GPU-storage buffer (re)configuration: Unity ComputeBuffer ctor / Material setters must run on the main thread.
	// Mirrors UE's ParticleScene::RenderModule_PreUpdate pattern: GPU-storage batches register here when set up,
	// and the main thread walks the registry once per frame (in SyncPreviousUpdateAndRunDeferredCallsIFN, after UpdateFence)
	// to call ::OnConfigureGPUStorageBuffers synchronously.
#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)
	void	RegisterGPUStorageBatch(CUnityGPUStorageBatch *batch);
	void	UnregisterGPUStorageBatch(CUnityGPUStorageBatch *batch);
	void	ConfigureGPUStorageBatchesIFN();
	// Any thread, never under the batch lock
	void	QueueGPUStorageRecord(CUnityGPUStorageBatch *batch);
	void	DequeueGPUStorageRecord(CUnityGPUStorageBatch *batch);
	// RenderThread, from the plugin event
	void	RecordGPUStorageBatchesIFN();
	// RenderThread, when there is no view
	void	DropGPUStorageRecordsIFN();
	void	InvalidateGPUStorageBatchBuffers(int managedRendererGUID);

	void	RetireD3D12Resource(ID3D12Resource *resource);
	void	FlushRetiredD3D12ResourcesIFN(bool force);

	// D3D12 updater lifecycle
	bool	D3D12Ready() const { return m_D3D12Ready; }
	// Call once per medium collection: each owns its own auto update manager, so each needs its own bind.
	bool	D3D12_InitIFN(CParticleUpdateManager_Auto *updateManagerAuto, CParticleSpatialStorageManager_Auto *spatialManagerAuto, ED3D12TaskQueue taskQueue);
	void	D3D12_Destroy();
	// RenderThread: Submit queued sim command-lists to the Unity D3D12 command queue
	void	D3D12_SubmitSimCommandLists();
	void	D3D12_SubmitSimCommandListsUpTo(ED3D12TaskQueue queue, u64 taskMark);
	void	D3D12_SubmitIfStarvedIFN();
	u64		D3D12_EnqueuedTaskMark(ED3D12TaskQueue queue);
	u64		D3D12_SubmittedTaskMark(ED3D12TaskQueue queue);
	// Any Thread: Enqueue callbacks registered on the SDK D3D12 contexts.
	void	D3D12_EnqueueTask(const PParticleUpdaterTaskD3D12 &task);
	void	D3D12_EnqueueGameThreadTask(const PParticleUpdaterTaskD3D12 &task);
#else
	void	ConfigureGPUStorageBatchesIFN() {}
	void	RecordGPUStorageBatchesIFN() {}
	void	DropGPUStorageRecordsIFN() {}
	void	D3D12_SubmitIfStarvedIFN() {}
	void	InvalidateGPUStorageBatchBuffers(int managedRendererGUID) { (void)managedRendererGUID; }
	void	RetireD3D12Resource(ID3D12Resource *resource) { (void)resource; }
	void	FlushRetiredD3D12ResourcesIFN(bool force) { (void)force; }
#endif // (PK_PARTICLES_UPDATER_USE_D3D12 != 0)

	//Events
private:
	struct	SPopcornFXEventListener
	{
		CStringId			m_EventName;
		TArray<u32>			m_Keys; // List of unique key
		TArray<u32>			m_EmittersIDs; // Can contain same effect ids, but bound to different delegates
		TArray<CEffectID>	m_EffectIDs; // Can contain same effect ids, but bound to different delegates

		bool				m_Triggered;

		SPopcornFXEventListener(const CStringId &eventName)
		:	m_EventName(eventName)
		,	m_Triggered(false)
		{
		}

		bool	operator==(const PopcornFX::CStringId &eventName) const
		{
			return eventName == m_EventName;
		}
	};

	struct	SPopcornFXEventListenerAssoc
	{
		SPopcornFXEventListener	*m_Event;
		TArray<u32>				m_EmittersIDs;
		TArray<CEffectID>		m_EffectIDs;
		CGuid					m_PayloadViewIndex;

		bool					m_Triggered;

		SPopcornFXEventListenerAssoc(SPopcornFXEventListener *eventListener)
		:	m_Event(eventListener)
		,	m_EffectIDs()
		,	m_PayloadViewIndex(PopcornFX::CGuid::INVALID)
		,	m_Triggered(false)
		{ }

		SPopcornFXEventListenerAssoc(SPopcornFXEventListener *eventListener, const PopcornFX::TArray<CEffectID> &effectIDs, const PopcornFX::CGuid &payloadViewIndex)
		:	m_Event(eventListener)
		,	m_EffectIDs(effectIDs)
		,	m_PayloadViewIndex(payloadViewIndex)
		,	m_Triggered(false)
		{ }
	};

public:
	struct	SPopcornFXPayloadValue
	{
		union
		{
			bool	m_ValueBool[4];
			u32		m_ValueInt[4];
			float	m_ValueFloat[4];
		};
	};

	struct	SPopcornFXPayload
	{
		CStringId						m_PayloadName;
		EBaseTypeID						m_PayloadType;

		TArray<SPopcornFXPayloadValue>	m_Values;

		SPopcornFXPayload(const CStringId &payloadName, const EBaseTypeID payloadType)
		:	m_PayloadName(payloadName)
		,	m_PayloadType(payloadType)
		{
		}

		bool	operator==(const CStringId &payloadName)
		{
			return payloadName == m_PayloadName;
		}
	};

	struct	SPopcornFXPayloadDesc
	{
		const char					*m_Name;
		u32							m_Type;
		u32							m_StartOffSet;
		u32							m_Length;
	};
private:

	struct	SPopcornFXPayloadView
	{
		const CParticleMedium		*m_PayloadMedium;
		u32							m_EventID;

		TArray<SPopcornFXPayload>	m_Payloads;

		u32							m_CurrentParticle;

		SPopcornFXPayloadView()
		:	m_PayloadMedium(null)
		,	m_EventID(0)
		,	m_CurrentParticle(0)
		{
		}

		SPopcornFXPayloadView(const CParticleMedium *medium, u32 eventID)
		:	m_PayloadMedium(medium)
		,	m_EventID(eventID)
		,	m_CurrentParticle(0)
		{
		}

		PK_FORCEINLINE bool						Valid() const { return m_PayloadMedium != null; }
		static SPopcornFXPayloadView			Invalid; // needed by TChunkedSlotArray
	};

	Threads::CCriticalSection					m_RaiseEventLock;
	TArray<SPopcornFXEventListener>				m_EventListeners;
	SPopcornFXPayloadView						*m_CurrentPayloadView;
	TChunkedSlotArray<SPopcornFXPayloadView>	m_PayloadViews;
	TArray<SPopcornFXEventListenerAssoc>		m_PendingEventAssocs;

	template <typename _OutType>
	void	_FillPayload(const PopcornFX::SPayloadElementView &srcPayloadElementData, SPopcornFXPayload &dstPayload);
	void	_FillPayloadBool(const PopcornFX::SPayloadElementView &srcPayloadElementData, SPopcornFXPayload &dstPayload, u32 dim);
	void	_RetrievePayload(const PopcornFX::SPayloadView &srcPayloadView, SPopcornFXPayloadView &dstPayloadView);

	void	_ClearPendingEventsNoLock();
	void	_ClearEvents();
	void	_PostUpdateEvents();

public:
	bool										RegisterEventListener(s32 guid, const CStringId &event, u32 unityKey);
	bool										UnregisterEventListener(s32 guid, const CStringId &event, u32 unityKey);
	bool										UnregisterEventListener(CPKFXEffect* particleEffect, const CStringId &eventNameID, u32 unityKey);
	void										UnregisterEffectAllEventsListeners(u32 guid);
	void										UnregisterEffectAllEventsListeners(CPKFXEffect* particleEffect);
	void										UnregisterAllEventsListeners();

	void										BroadcastEvent(	Threads::SThreadContext *threadCtx, CParticleMedium *parentMedium, u32 eventID,
																CStringId eventName, u32 count, const SUpdateTimeArgs &timeArgs, const TMemoryView<const float> &spawnDtToEnd,
																const TMemoryView<const CEffectID> &effectIDs, const SPayloadView &payloadView);

	inline TArray<SSoundInfo>		&GetSoundDatas(){ return m_SoundDatas;}
	inline u32						&GetTotalSoundParticleCount() { return m_TotalSoundParticleCount; }

	inline TArray<SDecalInfo>		&GetDecalDatas() { return m_DecalDatas; }
	inline u32						&GetTotalDecalParticleCount() { return m_TotalDecalParticleCount; }

protected:

	bool								_ResetParticleMediumCollections();
	void								_UninstallFrameCollectors();
	bool								_RefreshRenderContextViews();

	PMeshNew							m_CollisionMesh;
	float								m_CollisionMeshScale;
	CFloat3								m_CollisionMeshTranslate;
	CFloat4x4							m_CollisionMeshMatrixWithScale;
	CFloat4x4							m_CollisionMeshInvMatrixWithScale;
	bool								m_CollisionMeshUseTransforms;

private:
	struct SMediumCollectionSettings
	{
		bool	m_Initialized;
		bool	m_EnableDynamicEffectBounds;
		bool	m_EnableLocalizedPages;
		bool	m_EnableLocalizedByDefault;
		float	m_LODMinDist;
		float	m_LODMaxDist;
		float	m_LODMinMinDist;

		SMediumCollectionSettings()
		:	m_Initialized(false)
		,	m_EnableDynamicEffectBounds(false)
		,	m_EnableLocalizedPages(false)
		,	m_EnableLocalizedByDefault(false)
		,	m_LODMinDist(0.0f)
		,	m_LODMaxDist(1.0f)
		,	m_LODMinMinDist(1.0f)
		{
		}
	};

	SMediumCollectionSettings					m_MediumCollectionSettings;
	bool										m_IsMediumCollectionInitialized;

	// Unity render context:
	SUnityRenderContext							m_RenderContext;
	// For regular particles:
	CParticleMediumCollection					*m_ParticleMediumCollection;
	CUnityFrameCollector						*m_ParticleFrameCollector;
	// For mesh/Light particles when the wait on render thread option is enabled:
	CParticleMediumCollection					*m_GameThreadMediumCollection;
	CUnityFrameCollector						*m_GameThreadFrameCollector;

	EUpdateMode									m_UpdateMode;

	TArray<SUnitySceneView>						m_SceneViews;

	TArray<SSoundInfo>							m_SoundDatas;
	u32											m_TotalSoundParticleCount = 0;

	TArray<SDecalInfo>							m_DecalDatas;
	u32											m_TotalDecalParticleCount = 0;

	bool										m_EnableRaycastCollisions;

	bool										m_IsSingleThreaded;
	bool										m_WaitForUpdateOnRenderThread;

	bool										m_GameThreadCalled;

	bool										m_RenderThreadRegistered;

	// EndCollectingFrame callback:
	void										_CollectFrame(CParticleMediumCollection *medCol);

	Threads::CCriticalSection					m_test;
	PopcornFX::CTimer							m_UpdateTimer;
	// Render-thread update path: no update may start while the render thread fences and collects
	Threads::CCriticalSection					m_UpdateCollectLock;
	Threads::CCriticalSection					m_BuildDrawCallsLock;

	s32											m_UnityVersion = 0;
	bool										m_RaycastHitUsesEntityId = false;

	TAtomic<u32>								m_DeferredGPUStorageMirrorThread = 0;	// thread id + 1, 0 outside the scope
	ED3D12TaskQueue								m_DeferredGPUStorageMirrorQueue = D3D12TaskQueue_Particles;	// only read by the scope's thread

#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)
	bool										m_EnableD3D12 = false;
	bool										m_D3D12Ready = false;
	ID3D12Device								*m_D3D12_Device = null;
	u64											m_D3D12_TimestampFrequency = 0;

	void										_D3D12_UnbindCollection(CParticleMediumCollection *collection);

	Threads::CCriticalSection					m_D3D12_Tasks_Lock;
	struct	SD3D12TaskQueue
	{
		TArray<PParticleUpdaterTaskD3D12>	m_PendingTasks;
		u64									m_EnqueuedCount = 0;
		u64									m_SubmittedCount = 0;
	};
	SD3D12TaskQueue								m_D3D12_TaskQueues[__D3D12TaskQueue_Count];	// guarded by m_D3D12_Tasks_Lock

	void										_D3D12_EnqueueTask(ED3D12TaskQueue queue, const PParticleUpdaterTaskD3D12 &task);
	// Caller holds m_GPUStoragePendingRecordsLock
	void										_D3D12_SubmitUpToPendingMirrors();
	u32											m_D3D12_FramesSinceSubmit = 0;	// guarded by m_D3D12_Tasks_Lock

	// Registry of live GPU-storage batches, walked on the main thread to perform ConfigureLayout.
	Threads::CCriticalSection							m_GPUStorageBatchesLock;
	TArray<CUnityGPUStorageBatch *>						m_GPUStorageBatches;
	// Not m_GPUStorageBatchesLock: deadlock with managed calls
	Threads::CCriticalSection							m_GPUStoragePendingRecordsLock;
	TArray<CUnityGPUStorageBatch *>						m_GPUStoragePendingRecords;
	TArray<CUnityGPUStorageBatch *>						m_GPUStorageRenderBatches;	// m_GPUStorageBatches, guarded by m_GPUStoragePendingRecordsLock

	struct	SRetiredD3D12Resource
	{
		ID3D12Resource		*m_Resource = null;
		u64					m_FenceValue = 0;
		u32					m_RetiredFrame = 0;
	};
	Threads::CCriticalSection							m_RetiredD3D12ResourcesLock;
	TArray<SRetiredD3D12Resource>						m_RetiredD3D12Resources;
	u32													m_D3D12RetireFrame = 0;
#endif // (PK_PARTICLES_UPDATER_USE_D3D12 != 0)
};
PK_DECLARE_REFPTRCLASS(PKFXScene);

//----------------------------------------------------------------------------
__PK_API_END
