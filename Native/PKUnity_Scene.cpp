//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------

#include "precompiled.h"
#include "PKUnity_Scene.h"
#include "RuntimeManager.h"
#include "FxEffect.h"
#include "FxRendererSubView.h"
#include "NativeToManaged.h"

#include "ImplemGraphicsAPI/RenderAPI_Data.h"
#include "RenderingIntegration/UnityBatchDrawer_Billboard_GPUStorage.h"
#include "RenderingIntegration/UnityGPUStorageBatch.h"

#include <pk_particles_toolbox/include/pt_transforms.h>
#include <pk_particles/include/ps_effect.h>
#include <pk_particles/include/ps_system.h>
#include <pk_particles/include/ps_stats.h>
#include <pk_particles/include/ps_lod.h>
#include <pk_geometrics/include/ge_mesh_kdtree.h>
#include <pk_maths/include/pk_maths_primitives_plane.h>	// used for basic collisions against a ground plane
#include <pk_imaging/include/im_image.h>
#include <pk_kernel/include/kr_streams_memory.h>
#include <pk_kernel/include/kr_refcounted_buffer.h>
#include <pk_kernel/include/kr_caps_cpu.h>

#include <pk_particles/include/ps_descriptor.h>
#include <pk_render_helpers/include/render_features/rh_features_basic.h>
#include <pk_render_helpers/include/render_features/rh_features_vat_static.h>
#include <pk_render_helpers/include/render_features/rh_features_vat_skeletal.h>
#include <pk_kernel/include/kr_thread_pool_details.h>
#include <pk_render_helpers/include/draw_requests/rh_common.h>

#include <pk_particles/include/Updaters/Auto/updater_auto.h>
#include <pk_particles/include/Updaters/D3D12/updater_d3d12.h>
#include <pk_particles/include/Storage/Auto/storage_spatial_auto.h>
#include <pk_particles/include/Storage/D3D12/storage_spatial_d3d12.h>

#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)
#	include "UnityGraphicsAPI/IUnityGraphicsD3D12.h"
//Debug to do properly with lua
#	pragma comment(lib, "d3d12.lib") // D3D12SerializeRootSignature
#endif

extern volatile u32	g_UpdateId;

__PK_API_BEGIN

//----------------------------------------------------------------------------

CPKFXScene::CPKFXScene()
:	m_IsMediumCollectionInitialized(false)
,	m_ParticleMediumCollection(null)
,	m_ParticleFrameCollector(null)
,	m_GameThreadMediumCollection(null)
,	m_GameThreadFrameCollector(null)
,	m_UpdateMode(UpdateMode_Standard)
,	m_EnableRaycastCollisions(false)
,	m_IsSingleThreaded(false)
,	m_WaitForUpdateOnRenderThread(false)
,	m_GameThreadCalled(false)
,	m_RenderThreadRegistered(false)
{
	PK_ASSERT(CRuntimeManager::IsInstanceInitialized());
}

//----------------------------------------------------------------------------

CPKFXScene::~CPKFXScene()
{
	_ClearEvents();
#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)
	D3D12_Destroy();
#endif
	_UninstallFrameCollectors();
	PK_SAFE_DELETE(m_ParticleMediumCollection);
	PK_SAFE_DELETE(m_GameThreadMediumCollection);
	PK_SAFE_DELETE(m_GameThreadFrameCollector);
	PK_SAFE_DELETE(m_ParticleFrameCollector);
	FlushRetiredD3D12ResourcesIFN(true);
}

//----------------------------------------------------------------------------

bool	CPKFXScene::InitializeInstanceIFN(const SPopcornFxSettings *settings)
{
	if (settings != null)
	{
		return PopcornFXChangeSettings(*settings);
	}
	else
	{
		return _ResetParticleMediumCollections();
	}
}

//----------------------------------------------------------------------------

bool	CPKFXScene::UnityAPIDeviceIsInitialized(UnityGfxRenderer deviceType)
{
	if (!PK_VERIFY(m_ParticleFrameCollector != null))
	{
		CLog::Log(PK_ERROR, "CPKFXScene::UnityAPIDeviceIsInitialized: ParticleFrameCollector is NULL");
		return false;
	}
	m_RenderContext.m_RenderApiData = IRenderAPIData::GetRenderAPISpecificData(deviceType);
	if (m_RenderContext.m_RenderApiData != null)
		m_RenderContext.m_RenderApiData->LoadContextFunctions();
	return m_RenderContext.m_RenderApiData != null;
}

//----------------------------------------------------------------------------

bool	CPKFXScene::PopcornFXChangeSettings(const SPopcornFxSettings &settings)
{
	PK_SCOPEDLOCK(m_BuildDrawCallsLock);
	// Single threaded:
	m_IsSingleThreaded = (settings.m_SingleThreadedExecution == ManagedBool_True);
	m_EnableRaycastCollisions = (settings.m_EnableRaycastForCollisions == ManagedBool_True);
	m_UnityVersion = settings.m_UnityVersion;
	m_RaycastHitUsesEntityId = (settings.m_UnityVersion > 2023 && settings.m_RaycastHitSize == sizeof(RaycastHitEntityId));
	if (m_EnableRaycastCollisions)
	{
		if (settings.m_UnityVersion <= 2021)
		{
			if (settings.m_RaycastCommandSize != sizeof(RaycastCommand))
			{
				CLog::Log(PK_ERROR, "CPKFXScene::PopcornFXChangeSettings: The size of the RaycastCommand struct doesn't match. Did the layout changed? Disabling EnableRaycastCollisions.");
				m_EnableRaycastCollisions = false;
			}

			if (settings.m_RaycastHitSize != sizeof(RaycastHit))
			{
				CLog::Log(PK_ERROR, "CPKFXScene::PopcornFXChangeSettings: The size of the RaycastHit struct doesn't match. Did the layout changed? Disabling EnableRaycastCollisions.");
				m_EnableRaycastCollisions = false;
			}
		}
		else if (settings.m_UnityVersion <= 2023)
		{
			if (settings.m_RaycastCommandSize != sizeof(RaycastCommand2022OrNewer))
			{
				CLog::Log(PK_ERROR, "CPKFXScene::PopcornFXChangeSettings: The size of the RaycastCommand struct doesn't match. Did the layout changed? Disabling EnableRaycastCollisions.");
				m_EnableRaycastCollisions = false;
			}

			if (settings.m_RaycastHitSize != sizeof(RaycastHit2022OrNewer))
			{
				CLog::Log(PK_ERROR, "CPKFXScene::PopcornFXChangeSettings: The size of the RaycastHit struct doesn't match. Did the layout changed? Disabling EnableRaycastCollisions.");
				m_EnableRaycastCollisions = false;
			}
		}
		else
		{
			if (settings.m_RaycastCommandSize != sizeof(RaycastCommand6002OrNewer))
			{
				CLog::Log(PK_ERROR, "CPKFXScene::PopcornFXChangeSettings: The size of the RaycastCommand struct doesn't match. Did the layout changed? Disabling EnableRaycastCollisions.");
				m_EnableRaycastCollisions = false;
			}

			if (settings.m_RaycastHitSize != static_cast<int>(m_RaycastHitUsesEntityId ? sizeof(RaycastHitEntityId) : sizeof(RaycastHit2022OrNewer)))
			{
				CLog::Log(PK_ERROR, "CPKFXScene::PopcornFXChangeSettings: The size of the RaycastHit struct doesn't match. Did the layout changed? Disabling EnableRaycastCollisions.");
				m_EnableRaycastCollisions = false;
			}
		}
		if (settings.m_UnityVersion <= 2021)
		{
			if (settings.m_SpherecastCommandSize != sizeof(SphereCastCommand))
			{
				CLog::Log(PK_ERROR, "CPKFXScene::PopcornFXChangeSettings: The size of the SpherecastCommand struct doesn't match. Did the layout changed? Disabling EnableRaycastCollisions.");
				m_EnableRaycastCollisions = false;
			}

			if (settings.m_SpherecastHitSize != sizeof(SphereCastHit))
			{
				CLog::Log(PK_ERROR, "CPKFXScene::PopcornFXChangeSettings: The size of the SpherecastHit struct doesn't match. Did the layout changed? Disabling EnableRaycastCollisions.");
				m_EnableRaycastCollisions = false;
			}
		}
		else if (settings.m_UnityVersion <= 2023)
		{
				if (settings.m_SpherecastCommandSize != sizeof(SphereCastCommand2022OrNewer))
				{
					CLog::Log(PK_ERROR, "CPKFXScene::PopcornFXChangeSettings: The size of the SpherecastCommand struct doesn't match. Did the layout changed? Disabling EnableRaycastCollisions.");
					m_EnableRaycastCollisions = false;
				}

				if (settings.m_SpherecastHitSize != sizeof(SphereCastHit2022OrNewer))
				{
					CLog::Log(PK_ERROR, "CPKFXScene::PopcornFXChangeSettings: The size of the SpherecastHit struct doesn't match. Did the layout changed? Disabling EnableRaycastCollisions.");
					m_EnableRaycastCollisions = false;
				}
		}
		else
		{
			if (settings.m_SpherecastCommandSize != sizeof(SphereCastCommand6002OrNewer))
			{
				CLog::Log(PK_ERROR, "CPKFXScene::PopcornFXChangeSettings: The size of the SpherecastCommand struct doesn't match. Did the layout changed? Disabling EnableRaycastCollisions.");
				m_EnableRaycastCollisions = false;
			}

			if (settings.m_SpherecastHitSize != static_cast<int>(m_RaycastHitUsesEntityId ? sizeof(RaycastHitEntityId) : sizeof(SphereCastHit2022OrNewer)))
			{
				CLog::Log(PK_ERROR, "CPKFXScene::PopcornFXChangeSettings: The size of the SpherecastHit struct doesn't match. Did the layout changed? Disabling EnableRaycastCollisions.");
				m_EnableRaycastCollisions = false;
			}
		}
	}
	m_WaitForUpdateOnRenderThread = (!m_IsSingleThreaded && !m_EnableRaycastCollisions); //settings.m_SingleThreadedExecution == 0 && settings.m_EnableRaycastForCollisions == 0;

	m_MediumCollectionSettings.m_EnableDynamicEffectBounds = !(settings.m_DisableDynamicEffectBounds == ManagedBool_True);
	m_MediumCollectionSettings.m_EnableLocalizedPages = (settings.m_EnableLocalizedPages == ManagedBool_True);
	m_MediumCollectionSettings.m_EnableLocalizedByDefault = (settings.m_EnableLocalizedByDefault == ManagedBool_True);
	m_MediumCollectionSettings.m_LODMinDist = settings.m_LODMinDistance;
	m_MediumCollectionSettings.m_LODMaxDist = settings.m_LODMaxDistance;
	m_MediumCollectionSettings.m_LODMinMinDist = settings.m_LODMinMinDistance;
	m_MediumCollectionSettings.m_Initialized = true;

	// Reset the medium collections:
	if (!_ResetParticleMediumCollections())
	{
		CLog::Log(PK_ERROR, "CPKFXScene::PopcornFXChangeSettings: ResetParticleMediumCollections failed");
		return false;
	}

	Threads::PAbstractPool	poolAbstract = Scheduler::ThreadPool();
	CWorkerThreadPool		*pool = checked_cast<CWorkerThreadPool*>(poolAbstract.Get());

	if (pool != null)
	{
		if (m_EnableRaycastCollisions && !m_IsSingleThreaded)
		{
			const u32	kExecutionFilter = SimDataState_Scene_Physics; // bitwise combination of ready-states 'ESimulationState'
			// Make sure the main thread processes tasks when waiting, therefore pick up the physics tasks.
			// otherwise, will deadlock because UpdateFence() will wait forever for tasks that will never get picked by anyone.
			pool->SetWaitsProcessesTasks(true);
			pool->BroadcastExecutionFilter(kExecutionFilter); // set all threads to EXCLUDE the tasks calling physics
			pool->WriteExecutionFilter(CRuntimeManager::ExecFilter_BackgroundTask, CCurrentThread::ThreadID()); // set the current thread to not exclude anything but the set sampler
		}
		else if (!m_IsSingleThreaded)
		{
			pool->WriteExecutionFilter(CRuntimeManager::ExecFilter_BackgroundTask, CCurrentThread::ThreadID());
		}
		m_RenderThreadRegistered = false;
	}

	m_RenderContext.m_FreeUnusedBatches = settings.m_FreeUnusedBatches == ManagedBool_True;
	m_RenderContext.m_FrameCountBeforeFreeingUnusedBatches = settings.m_FrameCountBeforeFreeingUnusedBatches;

	return true;
}

void	CPKFXScene::TransformAllParticles(const CFloat3 &worldOffset)
{
	const ParticleToolbox::SSceneTransformDescriptor	desc(worldOffset);

	if (m_ParticleMediumCollection != null)
		ParticleToolbox::TransformDeferred(m_ParticleMediumCollection, desc);
	
	if (m_GameThreadMediumCollection != null)
		ParticleToolbox::TransformDeferred(m_GameThreadMediumCollection, desc);
}

//----------------------------------------------------------------------------

void	CPKFXScene::SyncPreviousUpdateAndRunDeferredCallsIFN()
{
	if (m_WaitForUpdateOnRenderThread)
			m_ParticleMediumCollection->UpdateFence();
	// Now that we are sure that the update of the previous frame is over, we can call all the deferred callbacks on the game thread:
	// Deferred Unity callbacks:
	CRuntimeManager::Instance().ExecDelayedManagedToNativeMethods();
	CRuntimeManager::Instance().ExecDelayedNativeToManagedMethods();
	CRuntimeManager::Instance().ExecDelayedManagedToNativeMethods();
	// Walk live GPU-storage batches and (re)configure their Unity-side ComputeBuffers
	// on the main thread (mirrors UE's ParticleScene::RenderModule_PreUpdate). Uses
	// the previous frame's collected DrawPass to drive the layout.
	ConfigureGPUStorageBatchesIFN();
	FlushRetiredD3D12ResourcesIFN(false);
	D3D12_SubmitIfStarvedIFN();
}

//----------------------------------------------------------------------------

bool	CPKFXScene::ShouldUpdatePopcorn()
{
	if (!m_WaitForUpdateOnRenderThread)
	{
		PK_ASSERT(m_ParticleMediumCollection != null);
		if (m_ParticleMediumCollection->CanSkipUpdate())
			return false;
	}
	else
	{
		PK_ASSERT(m_GameThreadMediumCollection != null);
		PK_ASSERT(m_ParticleMediumCollection != null);

		if (m_ParticleMediumCollection->CanSkipUpdate() &&
			m_GameThreadMediumCollection->CanSkipUpdate())
			return false;
	}

	return true;
}

//----------------------------------------------------------------------------

bool	CPKFXScene::_RefreshRenderContextViews()
{
	m_RenderContext.m_Views = TStridedMemoryView<SSceneView>(m_SceneViews.RawDataPointer(), m_SceneViews.Count(), sizeof(SUnitySceneView));
	return !m_RenderContext.m_Views.Empty();
}

//----------------------------------------------------------------------------

void	CPKFXScene::LaunchUpdate(float dt)
{
	PK_SCOPEDPROFILE();
#if		defined(PK_DURANGO)
	PK_TODO("Gore hack for Durango. revise the sample lib locks.");
	PK_SCOPEDLOCK(m_test);
#endif

#if	(PK_PARTICLES_HAS_STATS != 0)
	CLiveProfiler	&profiler = CRuntimeManager::Instance().GetProfiler();
	profiler.StartFrame();
#endif // (PK_PARTICLES_HAS_STATS != 0)

	//ResetSoundBuffer
	m_TotalSoundParticleCount = 0;
	m_SoundDatas.Clear();

	// ResetDecalBuffer
	m_TotalDecalParticleCount = 0;
	m_DecalDatas.Clear();

	const bool	hasViews = _RefreshRenderContextViews();

	if (UpdateMode() != UpdateMode_NoUpdate)
	{
		if (dt != 0.0f && ShouldUpdatePopcorn())
		{
			CRuntimeManager::Instance().BeforeUpdate();
			CRuntimeManager::Instance().Update(dt);

			if (!m_WaitForUpdateOnRenderThread)
			{
				PK_ASSERT(m_GameThreadMediumCollection == null);
#if	(PK_PARTICLES_HAS_STATS != 0)
				m_ParticleMediumCollection->Stats().Reset();
				PopcornFX::CTimer	updateTimer;
				updateTimer.Start();
#endif // (PK_PARTICLES_HAS_STATS != 0)

				m_ParticleMediumCollection->Update(dt);

				while (m_ParticleMediumCollection->UpdateFence(1)) { }
#if	(PK_PARTICLES_HAS_STATS != 0)
				float bbMediumCollectionTime = (float)updateTimer.Stop();
				profiler.AddReport("Particles", m_ParticleMediumCollection, bbMediumCollectionTime);
#endif // (PK_PARTICLES_HAS_STATS != 0)


				_PostUpdateEvents();

				if (!m_GameThreadCalled)
				{
					CScopedDeferredGPUStorageMirror	deferredMirror(*this, D3D12TaskQueue_Particles);

					m_GameThreadFrameCollector->CollectFrame();
					auto *newToRender = m_GameThreadFrameCollector->GetLastCollectedFrame();
					if (newToRender != null)
					{
						m_GameThreadFrameCollector->BuildNewFrame(newToRender);
						if (hasViews && m_GameThreadFrameCollector->BeginRenderBuiltFrame(m_RenderContext))
							m_GameThreadFrameCollector->EndRenderBuiltFrame(m_RenderContext);
					}

					m_ParticleFrameCollector->CollectFrame();
					newToRender = m_ParticleFrameCollector->GetLastCollectedFrame();
					if (newToRender != null)
					{
						m_ParticleFrameCollector->BuildNewFrame(newToRender);
						if (hasViews && m_ParticleFrameCollector->BeginRenderBuiltFrame(m_RenderContext))
							m_ParticleFrameCollector->EndRenderBuiltFrame(m_RenderContext);

						//m_RenderDataFactory.CustomStepFlagInactive();
					}
				}
				CRuntimeManager::Instance().AfterUpdate();

#if	(PK_PARTICLES_HAS_STATS != 0)
				profiler.EndFrame();
#endif // (PK_PARTICLES_HAS_STATS != 0)
			}
			else
			{
				_PostUpdateEvents();

				PK_ASSERT(m_GameThreadMediumCollection != null);
#if	(PK_PARTICLES_HAS_STATS != 0)
				m_GameThreadMediumCollection->Stats().Reset();
				PopcornFX::CTimer	meshUpdateTimer;
				meshUpdateTimer.Start();
#endif // (PK_PARTICLES_HAS_STATS != 0)
				// Mesh update and collect frame:
				m_GameThreadMediumCollection->Update(dt);
				m_GameThreadMediumCollection->UpdateFence();
#if	(PK_PARTICLES_HAS_STATS != 0)
				float meshMediumCollectionTime = (float)meshUpdateTimer.Stop();
				profiler.AddReport("Meshes", m_GameThreadMediumCollection, meshMediumCollectionTime);
#endif // (PK_PARTICLES_HAS_STATS != 0)

				{
					CScopedDeferredGPUStorageMirror	deferredMirror(*this, D3D12TaskQueue_GameThread);

					m_GameThreadFrameCollector->CollectFrame();
					auto *newToRender = m_GameThreadFrameCollector->GetLastCollectedFrame();
					if (newToRender != null)
					{
						m_GameThreadFrameCollector->BuildNewFrame(newToRender);

						if (hasViews && m_GameThreadFrameCollector->BeginRenderBuiltFrame(m_RenderContext))
							m_GameThreadFrameCollector->EndRenderBuiltFrame(m_RenderContext);
					}
				}
				// Then other particles update:
				PK_SCOPEDLOCK(m_UpdateCollectLock);
#if	(PK_PARTICLES_HAS_STATS != 0)
				m_ParticleMediumCollection->Stats().Reset();
				m_UpdateTimer.Start();
#endif // (PK_PARTICLES_HAS_STATS != 0)
				m_ParticleMediumCollection->Update(dt);
			}
		}
	}

	// SetSoundBuffer
	::OnSetSoundsBuffer(m_SoundDatas.RawDataPointer(), m_TotalSoundParticleCount);

	// SetDecalBuffer
	::OnSetDecalsBuffer(m_DecalDatas.RawDataPointer(), m_TotalDecalParticleCount);

	m_GameThreadCalled = true;
}

//----------------------------------------------------------------------------

CPKFXScene::CScopedDeferredGPUStorageMirror::CScopedDeferredGPUStorageMirror(CPKFXScene &scene, ED3D12TaskQueue simTaskQueue)
:	m_Scene(scene)
{
	const CThreadID	threadId = CCurrentThread::ThreadID();
	PK_ASSERT(threadId.Valid());
	PK_ASSERT(m_Scene.m_DeferredGPUStorageMirrorThread.Load() == 0);
	m_Scene.m_DeferredGPUStorageMirrorQueue = simTaskQueue;
	m_Scene.m_DeferredGPUStorageMirrorThread.Store(threadId.Valid() ? threadId.Get() + 1 : 0);
}

//----------------------------------------------------------------------------

CPKFXScene::CScopedDeferredGPUStorageMirror::~CScopedDeferredGPUStorageMirror()
{
	m_Scene.m_DeferredGPUStorageMirrorThread.Store(0);
}

//----------------------------------------------------------------------------

bool	CPKFXScene::IsGPUStorageMirrorDeferred(ED3D12TaskQueue &outSimTaskQueue) const
{
	const CThreadID	threadId = CCurrentThread::ThreadID();
	if (!threadId.Valid() || m_DeferredGPUStorageMirrorThread.Load() != threadId.Get() + 1)
		return false;
	outSimTaskQueue = m_DeferredGPUStorageMirrorQueue;
	return true;
}

//----------------------------------------------------------------------------

void	CPKFXScene::BuildDrawCalls(const SUnitySceneView &view)
{
	(void)view;
	PK_NAMEDSCOPEDPROFILE("CPKFXScene: BuildDrawCalls");
#if		defined(PK_DURANGO)
	PK_TODO("Gore hack for Durango. revise the sample lib locks.");
	PK_SCOPEDLOCK(m_test);
#endif

	PK_SCOPEDLOCK(m_BuildDrawCallsLock);
	if (!m_RenderContext.m_RenderApiData)
	{
		CLog::Log(PK_ERROR, "CPKFXScene::BuildDrawCalls: RenderApiData is NULL");
		return;
	}
	m_RenderContext.m_RenderApiData->BeginFrame();

	const bool	hasViews = _RefreshRenderContextViews();
#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)
	// Game-thread update path: submitted by RecordGPUStorageBatchesIFN
	if (!hasViews)
		D3D12_SubmitSimCommandLists();
#endif

	if (!hasViews)
	{
		DropGPUStorageRecordsIFN();
		m_RenderContext.m_RenderApiData->EndFrame();
		return;
	}

	if (m_WaitForUpdateOnRenderThread)
	{
#if	(PK_PARTICLES_HAS_STATS != 0)
		CLiveProfiler &profiler = CRuntimeManager::Instance().GetProfiler();
#endif // (PK_PARTICLES_HAS_STATS != 0)
		if (!m_RenderThreadRegistered)
		{
			Threads::PAbstractPool	poolAbstract = Scheduler::ThreadPool();
			CWorkerThreadPool		*pool = checked_cast<CWorkerThreadPool*>(poolAbstract.Get());
			if (pool != null)
			{
				// We want to exclude the background tasks from the UpdateFence done here:
				pool->WriteExecutionFilter(CRuntimeManager::ExecFilter_BackgroundTask, CCurrentThread::ThreadID());
			}
			m_RenderThreadRegistered = true;
		}

		{
			PK_SCOPEDLOCK(m_UpdateCollectLock);
			m_ParticleMediumCollection->UpdateFence();

#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)
			D3D12_SubmitSimCommandListsUpTo(D3D12TaskQueue_Particles, ~0ULL);
#endif

#if	(PK_PARTICLES_HAS_STATS != 0)
			float bbMediumCollectionTime = (float)m_UpdateTimer.Stop();
			profiler.AddReport("Particles", m_ParticleMediumCollection, bbMediumCollectionTime);
#endif // (PK_PARTICLES_HAS_STATS != 0)

			m_ParticleFrameCollector->CollectFrame();
		}
		auto *newToRender = m_ParticleFrameCollector->GetLastCollectedFrame();
		if (newToRender != null)
		{
			m_ParticleFrameCollector->BuildNewFrame(newToRender);

			if (m_ParticleFrameCollector->BeginRenderBuiltFrame(m_RenderContext))
				m_ParticleFrameCollector->EndRenderBuiltFrame(m_RenderContext);
			m_ParticleFrameCollector->Render(m_RenderContext, true, kGameThreadGenDrawCallsSteps);
		}
		//m_RenderDataFactory.CustomStepFlagInactive();

#if	(PK_PARTICLES_HAS_STATS != 0)
		profiler.EndFrame();
#endif // (PK_PARTICLES_HAS_STATS != 0)
	}
	if (m_ParticleFrameCollector->RenderedFrame() != null)
	{
		m_ParticleFrameCollector->Render(m_RenderContext, true, kRenderThreadGenDrawCallsSteps);
	}
	RecordGPUStorageBatchesIFN();
	m_GameThreadCalled = false;

	m_RenderContext.m_RenderApiData->EndFrame();

}

//----------------------------------------------------------------------------

CParticleMediumCollection	*CPKFXScene::GetParticleMediumCollection(bool requiresGameThreadCollect) const
{
	const bool	_requiresGameThreadCollect = m_WaitForUpdateOnRenderThread && requiresGameThreadCollect && !m_EnableRaycastCollisions;
	return _requiresGameThreadCollect ? m_GameThreadMediumCollection: m_ParticleMediumCollection;
}

//----------------------------------------------------------------------------

void	CPKFXScene::Reset()
{
	PK_SCOPEDLOCK(m_BuildDrawCallsLock);
	if (m_ParticleMediumCollection != null)
		m_ParticleMediumCollection->Clear();
	if (m_GameThreadMediumCollection != null)
		m_GameThreadMediumCollection->Clear();
	if (m_ParticleFrameCollector != null)
		m_ParticleFrameCollector->Reset();
	if (m_GameThreadFrameCollector != null)
		m_GameThreadFrameCollector->Reset();
}

//----------------------------------------------------------------------------

void	CPKFXScene::HardReset()
{
	_ResetParticleMediumCollections();
}

//----------------------------------------------------------------------------

void	CPKFXScene::UnsetCollisionMesh()
{
	m_CollisionMesh = null;
	m_CollisionMeshUseTransforms = false;
}

//----------------------------------------------------------------------------

void	CPKFXScene::SetCollisionMesh(const PMeshNew &mesh)
{
	m_CollisionMesh = mesh;
	m_CollisionMeshUseTransforms = false;
}

//----------------------------------------------------------------------------

template <typename _HitType>
static void	_FillTraceResults(const _HitType *resBuffer, const CFloat4 *directions, const Colliders::STracePacket &results)
{
	for (u32 i = 0; i < results.Count(); ++i)
	{
		if (resBuffer[i].collider != 0)
		{
			results.m_HitTimes_Aligned16[i] = resBuffer[i].distance;
			if (results.m_ContactNormals_Aligned16 != null)
				results.m_ContactNormals_Aligned16[i].xyz() = resBuffer[i].normal;
			if (results.m_ContactPoints_Aligned16 != null)
				results.m_ContactPoints_Aligned16[i].xyz() = resBuffer[i].point;

			if (results.m_ContactObjects_Aligned16 != null)
			{
				if (results.m_HitTimes_Aligned16[i] < directions[i].w())
				{
					results.m_ContactObjects_Aligned16[i] = CollidableObject::DEFAULT;
				}
				else
				{
					results.m_ContactObjects_Aligned16[i] = null;
				}
			}
		}
	}
}

//----------------------------------------------------------------------------

void	CPKFXScene::RayTracePacket(	const Colliders::STraceFilter &traceFilter,
									const Colliders::SRayPacket &packet,
									const Colliders::STracePacket &results)
{
	// pre-conditions
	PK_ASSERT(packet.m_RayOrigins_Aligned16.Count() == packet.m_RayDirectionsAndLengths_Aligned16.Count());
	PK_ASSERT(results.Count() == packet.m_RayOrigins_Aligned16.Count());

	if (!m_EnableRaycastCollisions)
	{
		PK_NAMEDSCOPEDPROFILE("CParticleSceneInterface: RayTracePacket Collision Mesh");

		if (m_CollisionMesh != null)
		{
			if (m_CollisionMeshUseTransforms)
				m_CollisionMesh->TracePacket(CMeshNew::STraceFlags(), packet, results, &m_CollisionMeshMatrixWithScale, &m_CollisionMeshInvMatrixWithScale, null);
			else
				m_CollisionMesh->TracePacket(CMeshNew::STraceFlags(), packet, results, null);
		}
	}
	else
	{
		PK_NAMEDSCOPEDPROFILE("CParticleSceneInterface: RayTracePacket Dynamic Collision");

		const bool		sphereSweepDisabled = packet.m_RaySweepRadii_Aligned16.Empty();

		if (sphereSweepDisabled)
		{
			void* cmd = null;

			::OnRaycastStart(packet.m_RayOrigins_Aligned16.Count(), &cmd);

			const CFloat4* origins = packet.m_RayOrigins_Aligned16.Data();
			const CFloat4* directions = packet.m_RayDirectionsAndLengths_Aligned16.Data();
			s32				layerMask = traceFilter.m_FilterFlags == 0 ? -5/*Physics.DefaultRaycastLayers*/ : (1 << traceFilter.m_FilterFlags);

			// 'cmd' is the managed NativeArray<RaycastCommand> storage: the mirror picked here must be the
			// one PopcornFXChangeSettings validated the managed size against, or we write at the wrong stride.
			if (m_UnityVersion <= 2021)
			{
				RaycastCommand* cmdBuffer = (RaycastCommand*)cmd;
				for (u32 i = 0; i < packet.m_RayOrigins_Aligned16.Count(); ++i)
				{
					cmdBuffer[i].from = origins[i].xyz();
					cmdBuffer[i].direction = directions[i].xyz();
					cmdBuffer[i].layerMask = layerMask;
					cmdBuffer[i].distance = directions[i].w();
					cmdBuffer[i].maxHits = 1;
				}
			}
			else if (m_UnityVersion <= 2023)
			{
				RaycastCommand2022OrNewer* cmdBuffer2022orNewer = (RaycastCommand2022OrNewer*)cmd;
				for (u32 i = 0; i < packet.m_RayOrigins_Aligned16.Count(); ++i)
				{
					cmdBuffer2022orNewer[i].from = origins[i].xyz();
					cmdBuffer2022orNewer[i].direction = directions[i].xyz();
					cmdBuffer2022orNewer[i].queryParams.layerMask = layerMask;
					cmdBuffer2022orNewer[i].distance = directions[i].w();
				}
			}
			else
			{
				RaycastCommand6002OrNewer* cmdBuffer6002orNewer = (RaycastCommand6002OrNewer*)cmd;
				for (u32 i = 0; i < packet.m_RayOrigins_Aligned16.Count(); ++i)
				{
					cmdBuffer6002orNewer[i].from = origins[i].xyz();
					cmdBuffer6002orNewer[i].direction = directions[i].xyz();
					cmdBuffer6002orNewer[i].queryParams.layerMask = layerMask;
					cmdBuffer6002orNewer[i].distance = directions[i].w();
				}
			}

			CGuid	currentThreadId = CCurrentThread::ThreadID();

			if (!currentThreadId.Valid()) // Cannot resolve the ray-cast without a threadID
				return;

			void* res = null;

			::OnRaycastPack(&res);



			if (m_UnityVersion <= 2021)
				_FillTraceResults((const RaycastHit*)res, directions, results);
			else if (m_RaycastHitUsesEntityId)
				_FillTraceResults((const RaycastHitEntityId*)res, directions, results);
			else
				_FillTraceResults((const RaycastHit2022OrNewer*)res, directions, results);
		}
		else
		{
			void* cmd = null;

			::OnSpherecastStart(packet.m_RayOrigins_Aligned16.Count(), &cmd);

			const CFloat4	*origins = packet.m_RayOrigins_Aligned16.Data();
			const CFloat4	*directions = packet.m_RayDirectionsAndLengths_Aligned16.Data();
			const float		*radii = packet.m_RaySweepRadii_Aligned16.Data();
			s32				layerMask = traceFilter.m_FilterFlags == 0 ? -5/*Physics.DefaultRaycastLayers*/ : (1 << traceFilter.m_FilterFlags);

			if (m_UnityVersion <= 2021)
			{
				SphereCastCommand	*cmdBuffer = (SphereCastCommand*)cmd;
				for (u32 i = 0; i < packet.m_RayOrigins_Aligned16.Count(); ++i)
				{
					cmdBuffer[i].from = origins[i].xyz();
					cmdBuffer[i].direction = directions[i].xyz();
					cmdBuffer[i].layerMask = layerMask;
					cmdBuffer[i].distance = directions[i].w();
					cmdBuffer[i].radius = radii[i];
					cmdBuffer[i].maxHit = 1;
				}
			}
			else if (m_UnityVersion <= 2023)
			{
				SphereCastCommand2022OrNewer	*cmdBuffer = (SphereCastCommand2022OrNewer*)cmd;
				for (u32 i = 0; i < packet.m_RayOrigins_Aligned16.Count(); ++i)
				{
					cmdBuffer[i].from = origins[i].xyz();
					cmdBuffer[i].direction = directions[i].xyz();
					cmdBuffer[i].queryParams.layerMask = layerMask;
					cmdBuffer[i].distance = directions[i].w();
					cmdBuffer[i].radius = radii[i];
				}
			}
			else
			{
				SphereCastCommand6002OrNewer	*cmdBuffer = (SphereCastCommand6002OrNewer*)cmd;
				for (u32 i = 0; i < packet.m_RayOrigins_Aligned16.Count(); ++i)
				{
					cmdBuffer[i].from = origins[i].xyz();
					cmdBuffer[i].direction = directions[i].xyz();
					cmdBuffer[i].queryParams.layerMask = layerMask;
					cmdBuffer[i].distance = directions[i].w();
					cmdBuffer[i].radius = radii[i];
				}
			}

			CGuid	currentThreadId = CCurrentThread::ThreadID();

			if (!currentThreadId.Valid()) // Cannot resolve the ray-cast without a threadID
				return;

			void	*res = null;

			::OnSpherecastPack(&res);

			if (m_RaycastHitUsesEntityId)
				_FillTraceResults((const RaycastHitEntityId*)res, directions, results);
			else
				_FillTraceResults((const SphereCastHit*)res, directions, results);
		}

	}
}

//----------------------------------------------------------------------------

TMemoryView<const float * const>	CPKFXScene::GetAudioSpectrum(CStringId channelGroup, u32 &outBaseCount) const
{
	return CRuntimeManager::Instance().GetSpectrumPyramid(channelGroup, outBaseCount);
}

//----------------------------------------------------------------------------

TMemoryView<const float * const>	CPKFXScene::GetAudioWaveform(CStringId channelGroup, u32 &outBaseCount) const
{
	return CRuntimeManager::Instance().GetWaveformPyramid(channelGroup, outBaseCount);
}

//----------------------------------------------------------------------------

bool	CPKFXScene::GameThread_WaitForUpdateEnd()
{
	// Can get called before update startup (med col creation)
	if (m_WaitForUpdateOnRenderThread && m_ParticleMediumCollection != null)
		m_ParticleMediumCollection->UpdateFence();
	else if (m_GameThreadMediumCollection != null)
		m_GameThreadMediumCollection->UpdateFence();
	return true;
}

//----------------------------------------------------------------------------
// Events
//----------------------------------------------------------------------------

//----------------------------------------------------------------------------

// static
CPKFXScene::SPopcornFXPayloadView	CPKFXScene::SPopcornFXPayloadView::Invalid = CPKFXScene::SPopcornFXPayloadView();
//

bool	operator==(const CPKFXScene::SPopcornFXPayload &other, const CStringId &payloadName)
{
	return payloadName == other.m_PayloadName;
}

template <typename _OutType>
void	CPKFXScene::_FillPayload(const PopcornFX::SPayloadElementView &srcPayloadElementData, SPopcornFXPayload &dstPayload)
{
	const u32		valueOffset = dstPayload.m_Values.Count();
	const u32		particleCount = srcPayloadElementData.m_Data.m_Count;
	const u32		particleStride = srcPayloadElementData.m_Data.m_Stride;

	if (!PK_VERIFY(dstPayload.m_Values.Resize(valueOffset + particleCount)))
		return;

	PK_ASSERT(particleStride == 0 || particleStride == sizeof(_OutType)); // runtime should enforce that

	_OutType * __restrict			dstPtr = reinterpret_cast<_OutType*>(&dstPayload.m_Values[valueOffset]);
	const _OutType * __restrict		srcPtr = reinterpret_cast<const _OutType*>(srcPayloadElementData.m_Data.m_RawDataPtr);
	if (particleStride == 0)
	{
		_OutType splat;
		memcpy(&splat, srcPtr, sizeof(_OutType));
		Mem::FillN<sizeof(dstPayload.m_Values[0])>(dstPtr, &splat, particleCount); // efficient mem fill when src is virtual
	}
	else
	{
		const _OutType *dstPtrStop = Mem::AdvanceRawPointer(dstPtr, particleCount * sizeof(dstPayload.m_Values[0]));
		while (dstPtr < dstPtrStop)
		{
			*dstPtr = *srcPtr;
			srcPtr++;
			dstPtr = Mem::AdvanceRawPointer(dstPtr, sizeof(dstPayload.m_Values[0]));
		}
	}
}

//----------------------------------------------------------------------------

void	CPKFXScene::_FillPayloadBool(const PopcornFX::SPayloadElementView &srcPayloadElementData, SPopcornFXPayload &dstPayload, u32 dim)
{
	const u32	valueOffset = dstPayload.m_Values.Count();
	const u32	particleCount = srcPayloadElementData.m_Data.m_Count;
	const u32	particleStride = srcPayloadElementData.m_Data.m_Stride;

	if (!PK_VERIFY(dstPayload.m_Values.Resize(valueOffset + particleCount)))
		return;

	for (u32 iParticle = 0; iParticle < particleCount; ++iParticle)
	{
		SPopcornFXPayloadValue	&value = dstPayload.m_Values[valueOffset + iParticle];
		const u32				*srcPtr = (u32*)&srcPayloadElementData.m_Data.m_RawDataPtr[iParticle * particleStride];

		for (u32 dimIdx = 0; dimIdx < dim; dimIdx++)
			value.m_ValueBool[dimIdx] = (srcPtr[dimIdx] != 0);
	}
}

void	CPKFXScene::_RetrievePayload(const PopcornFX::SPayloadView &srcPayloadView, SPopcornFXPayloadView &dstPayloadView)
{
	dstPayloadView.m_Payloads.Reserve(srcPayloadView.m_PayloadElements.Count());

	// loop on payloads
	const u32	payloadElementsCount = srcPayloadView.m_PayloadElements.Count();
	for (u32 iPayloadElement = 0; iPayloadElement < payloadElementsCount; ++iPayloadElement)
	{
		const PopcornFX::SParticleDeclaration::SEvent::SPayload	&srcPayload = srcPayloadView.m_EventDesc->m_Payload[iPayloadElement];

		// search for existing payload
		PopcornFX::CGuid					payloadIndex = dstPayloadView.m_Payloads.IndexOf(srcPayload.m_NameGUID);

		const EBaseTypeID	payloadElementType = srcPayload.m_Type;

		if (!payloadIndex.Valid()) // new payload
		{
			payloadIndex = dstPayloadView.m_Payloads.PushBack(SPopcornFXPayload(srcPayload.m_NameGUID, payloadElementType));
			if (!PK_VERIFY(payloadIndex.Valid()))
				continue;
		}

		switch (payloadElementType)
		{
		case	BaseType_Bool:
			_FillPayloadBool(srcPayloadView.m_PayloadElements[iPayloadElement], dstPayloadView.m_Payloads[payloadIndex], 1);
			break;
		case	BaseType_Bool2:
			_FillPayloadBool(srcPayloadView.m_PayloadElements[iPayloadElement], dstPayloadView.m_Payloads[payloadIndex], 2);
			break;
		case	BaseType_Bool3:
			_FillPayloadBool(srcPayloadView.m_PayloadElements[iPayloadElement], dstPayloadView.m_Payloads[payloadIndex], 3);
			break;
		case	BaseType_Bool4:
			_FillPayloadBool(srcPayloadView.m_PayloadElements[iPayloadElement], dstPayloadView.m_Payloads[payloadIndex], 4);
			break;
		case	BaseType_Float:
		case	BaseType_I32:
			_FillPayload<s32>(srcPayloadView.m_PayloadElements[iPayloadElement], dstPayloadView.m_Payloads[payloadIndex]);
			break;
		case	BaseType_Float2:
		case	BaseType_Int2:
			_FillPayload<CInt2>(srcPayloadView.m_PayloadElements[iPayloadElement], dstPayloadView.m_Payloads[payloadIndex]);
			break;
		case	BaseType_Float3:
		case	BaseType_Int3:
			_FillPayload<CInt3>(srcPayloadView.m_PayloadElements[iPayloadElement], dstPayloadView.m_Payloads[payloadIndex]);
			break;
		case	BaseType_Float4:
		case	BaseType_Quaternion:
		case	BaseType_Int4:
			_FillPayload<CInt4>(srcPayloadView.m_PayloadElements[iPayloadElement], dstPayloadView.m_Payloads[payloadIndex]);
			break;
		default:
			break;
		}
	}

	// Check that all SPopcornFXPayload::m_Values.Count() are the same for all SPopcornFXPayload
	PK_ONLY_IF_ASSERTS(
		const u32	payloadViewsCount = m_PayloadViews.Count();
		for (u32 iPayloadView = 0; iPayloadView < payloadViewsCount; ++iPayloadView)
		{
			const PopcornFX::TArray<SPopcornFXPayload>	&payloads = m_PayloadViews[iPayloadView].m_Payloads;

			if (payloads.Count() > 0)
			{
				const u32	firstPayloadValuesCount = payloads[0].m_Values.Count();

				const u32	payloadsCount = payloads.Count();
				for (u32 iPayloadIndex = 1; iPayloadIndex < payloadsCount; ++iPayloadIndex)
					PK_ASSERT(firstPayloadValuesCount == payloads[iPayloadIndex].m_Values.Count());
			}
		}
	);
}

void CPKFXScene::_ClearPendingEventsNoLock()
{
	const u32	payloadViewsCount = m_PayloadViews.Count();

	for (u32 iPayloadView = 0; iPayloadView < payloadViewsCount; ++iPayloadView)
	{
		SPopcornFXPayloadView	&payloadView = m_PayloadViews[iPayloadView];

		if (payloadView.Valid())
		{
			payloadView.m_PayloadMedium = null;
			payloadView.m_Payloads.Clear();
			payloadView.m_CurrentParticle = 0;
		}
	}
	m_PendingEventAssocs.Clear();
	u32 iEventCount = m_EventListeners.Count();
	for (u32 iEvent = 0; iEvent < iEventCount; ++iEvent)
	{
		m_EventListeners[iEvent].m_Triggered = false;
	}
}

void	CPKFXScene::_ClearEvents()
{
	PK_SCOPEDLOCK(m_RaiseEventLock);

	m_PayloadViews.Clean();
	m_PendingEventAssocs.Clear();
	m_EventListeners.Clear();
}

void	CPKFXScene::_PostUpdateEvents()
{
	PK_SCOPEDPROFILE();
	PK_ASSERT(CCurrentThread::IsMainThread());

	const u32	elAssocCount = m_PendingEventAssocs.Count();
	for (u32 iAssoc = 0; iAssoc < elAssocCount; ++iAssoc)
	{
		SPopcornFXEventListenerAssoc		&assoc = m_PendingEventAssocs[iAssoc];
		const TArray<CEffectID>				&effectIDs = assoc.m_EffectIDs;
		const u32							eventCount = effectIDs.Count();


		TArray<SPopcornFXPayloadValue>		payloadValues;
		TArray<SPopcornFXPayloadDesc>		payloadDescs;

		if (assoc.m_Event->m_Triggered)
			continue;

		m_CurrentPayloadView = &m_PayloadViews[assoc.m_PayloadViewIndex];

		for (u32 iEvent = 0; iEvent < eventCount; ++iEvent)
		{
			if (assoc.m_Event->m_Triggered)
				continue;
			// execute callbacks that match with effect ID
			const u32	keysCount = assoc.m_Event->m_Keys.Count();

			PK_ASSERT(keysCount == assoc.m_Event->m_EffectIDs.Count());
			for (u32 iKeys = 0; iKeys < keysCount; ++iKeys)
			{
				if (assoc.m_Event->m_Triggered)
					continue;

				CEffectID	effectId = assoc.m_Event->m_EffectIDs[iKeys];

				if (effectId == assoc.m_EffectIDs[iEvent] && !assoc.m_Event->m_Triggered)
				{
					const char						*eventName = assoc.m_Event->m_EventName.ToStringData();
					u32								insertOffset = 0;

					payloadValues.Clear();
					payloadDescs.Clear();

					payloadDescs.Resize(m_CurrentPayloadView->m_Payloads.Count());
					for (u32 iPayloads = 0; iPayloads < m_CurrentPayloadView->m_Payloads.Count(); ++iPayloads)
					{
						const u32				payloadCount = m_CurrentPayloadView->m_Payloads[iPayloads].m_Values.Count();
						SPopcornFXPayloadDesc	&currentPayloadDesc = payloadDescs[iPayloads];

						currentPayloadDesc.m_Name = m_CurrentPayloadView->m_Payloads[iPayloads].m_PayloadName.ToStringData();
						currentPayloadDesc.m_Type = m_CurrentPayloadView->m_Payloads[iPayloads].m_PayloadType;
						currentPayloadDesc.m_Length = payloadCount;
						currentPayloadDesc.m_StartOffSet = payloadValues.Count();

						payloadValues.InsertArray(m_CurrentPayloadView->m_Payloads[iPayloads].m_Values, insertOffset);
						insertOffset += payloadCount;
					}
					OnRaiseEvent(assoc.m_Event->m_EmittersIDs[iKeys], assoc.m_Event->m_Keys[iKeys], eventName, payloadDescs.Count(), payloadDescs.RawDataPointer(), payloadValues.RawDataPointer());
					assoc.m_Event->m_Triggered = true;
				}
			}
			++m_CurrentPayloadView->m_CurrentParticle;
		}
	}
	_ClearPendingEventsNoLock();
}

bool	CPKFXScene::RegisterEventListener(s32 guid, const CStringId &event, u32 unityKey)
{
	CRuntimeManager	&runtimeManager = CRuntimeManager::Instance();
	CPKFXEffect		*fx = runtimeManager.FxGet(guid);

	PK_ASSERT(fx != null);
	if (fx == null)
		return false;

	CEffectID effectId = fx->GetEffectInstance()->EffectID();
	if (!effectId.Valid())
		return false;
	const FastDelegate<CParticleEffect::EventCallback>	broadcastCallback(this, &CPKFXScene::BroadcastEvent);

	if (!fx->RegisterEventCallback(broadcastCallback, event))
	{
		CLog::Log(PK_ERROR, "Register Event \"%s\" Failed", event.ToStringData());
		return false;
	}


	CGuid	eventListenerIndex = m_EventListeners.IndexOf(event);
	if (!eventListenerIndex.Valid())
	{
		// First listener registered for this event, register it.
		eventListenerIndex = m_EventListeners.PushBack(event);
	}
	if (PK_VERIFY(eventListenerIndex.Valid()))
	{
		SPopcornFXEventListener	&eventListener = m_EventListeners[eventListenerIndex];

		if (!PK_VERIFY(eventListener.m_EmittersIDs.PushBack(guid).Valid()) ||
			!PK_VERIFY(eventListener.m_Keys.PushBack(unityKey).Valid()) ||
			!PK_VERIFY(eventListener.m_EffectIDs.PushBack(effectId).Valid()))
			return false;

		PK_ASSERT(eventListener.m_Keys.Count() == eventListener.m_EffectIDs.Count());
		return true;
	}
	return false;
}

bool	CPKFXScene::UnregisterEventListener(s32 guid, const CStringId &event, u32 unityKey)
{
	CRuntimeManager	&runtimeManager = CRuntimeManager::Instance();
	CPKFXEffect		*fx = runtimeManager.FxGet(guid);

	PK_ASSERT(fx != null);
	if (fx == null)
		return false;

	return UnregisterEventListener(fx, event, unityKey);
}

bool	CPKFXScene::UnregisterEventListener(CPKFXEffect* particleEffect, const CStringId &eventNameID, u32 unityKey)
{
	if (m_EventListeners.Empty())
		return false;
	const FastDelegate<CParticleEffect::EventCallback>	broadcastCallback(this, &CPKFXScene::BroadcastEvent);

	particleEffect->UnregisterEventCallback(broadcastCallback, eventNameID);

	const CGuid	eventListenerIndex = m_EventListeners.IndexOf(eventNameID);
	if (eventListenerIndex.Valid())
	{
		SPopcornFXEventListener	&eventListener = m_EventListeners[eventListenerIndex];
		const u32				keyCount = eventListener.m_Keys.Count();

		PK_ASSERT(eventListener.m_Keys.Count() == eventListener.m_EffectIDs.Count());
		for (u32 iKey = 0; iKey < keyCount; ++iKey)
		{
			if (eventListener.m_Keys[iKey] == unityKey)
			{
				PK_ASSERT(particleEffect->GetEffectInstance()->EffectID() == eventListener.m_EffectIDs[iKey]); // Should not happen
				eventListener.m_EmittersIDs.Remove(iKey);
				eventListener.m_Keys.Remove(iKey);
				eventListener.m_EffectIDs.Remove(iKey);
				_ClearPendingEventsNoLock();
				return true;
			}
		}
	}
	return false;
}

void CPKFXScene::UnregisterEffectAllEventsListeners(u32 guid)
{
	CRuntimeManager	&runtimeManager = CRuntimeManager::Instance();
	CPKFXEffect		*fx = runtimeManager.FxGet(guid);

	PK_ASSERT(fx != null);
	if (fx == null)
		return;

	return UnregisterEffectAllEventsListeners(fx);
}

void	CPKFXScene::UnregisterEffectAllEventsListeners(CPKFXEffect* particleEffect)
{
	if (m_EventListeners.Empty())
		return;

	const FastDelegate<CParticleEffect::EventCallback>		broadcastCallback(this, &CPKFXScene::BroadcastEvent);
	const u32												eventListenersCount = m_EventListeners.Count();

	for (u32 iEventListener = 0; iEventListener < eventListenersCount; ++iEventListener)
	{
		SPopcornFXEventListener	&eventListener = m_EventListeners[iEventListener];

		bool callbackUnregistered = false;

		PK_ASSERT(eventListener.m_Keys.Count() == eventListener.m_EffectIDs.Count());
		for (u32 iEffectID = 0; iEffectID < eventListener.m_EffectIDs.Count(); ++iEffectID)
		{
			if (eventListener.m_EffectIDs[iEffectID] == particleEffect->GetEffectInstance()->EffectID())
			{
				if (!callbackUnregistered)
				{
					callbackUnregistered = true;
					particleEffect->UnregisterEventCallback(broadcastCallback, eventListener.m_EventName);
				}
				eventListener.m_EmittersIDs.Remove(iEffectID);
				eventListener.m_Keys.Remove(iEffectID);
				eventListener.m_EffectIDs.Remove(iEffectID);
				--iEffectID;
			}
		}
	}
	_ClearPendingEventsNoLock();
}

void CPKFXScene::UnregisterAllEventsListeners()
{
	_ClearEvents();
}

void	CPKFXScene::BroadcastEvent(	Threads::SThreadContext				*threadCtx,
									CParticleMedium						*parentMedium,
									u32									eventID,
									CStringId							eventName,
									u32									count,
									const SUpdateTimeArgs				&timeArgs,
									const TMemoryView<const float>		&spawnDtToEnd,
									const TMemoryView<const CEffectID>	&effectIDs,
									const SPayloadView					&payloadView)
{
	(void)spawnDtToEnd;
	(void)count;
	(void)timeArgs;
	(void)threadCtx;

	PK_SCOPEDPROFILE();
	const PopcornFX::CGuid	eventListenerIndex = m_EventListeners.IndexOf(eventName);
	// Is an event listener was registered for this specific event, if not, return
	if (!eventListenerIndex.Valid())
		return;

	PK_TODO("Find a way to reduce this lock");
	PK_SCOPEDLOCK(m_RaiseEventLock);

	// search for existing payload view
	PopcornFX::CGuid		payloadViewIndex = PopcornFX::CGuid::INVALID;

	const u32				payloadViewsCount = m_PayloadViews.Count();
	for (u32 iPayloadView = 0; iPayloadView < payloadViewsCount; ++iPayloadView)
	{
		const SPopcornFXPayloadView	&currPayloadView = m_PayloadViews[iPayloadView];
		if (currPayloadView.Valid() && currPayloadView.m_EventID == eventID && currPayloadView.m_PayloadMedium == parentMedium)
		{
			payloadViewIndex = iPayloadView;
			break;
		}
	}

	if (!payloadViewIndex.Valid()) // new payload view
	{
		payloadViewIndex = m_PayloadViews.Insert(SPopcornFXPayloadView(parentMedium, eventID));
		if (!PK_VERIFY(payloadViewIndex.Valid()))
			return;
	}

	_RetrievePayload(payloadView, m_PayloadViews[payloadViewIndex]);

	// create new event
	SPopcornFXEventListenerAssoc	newAssoc(&m_EventListeners[eventListenerIndex], effectIDs, payloadViewIndex);

	if (!PK_VERIFY(m_PendingEventAssocs.PushBack(newAssoc).Valid())) // add event listener to pending array
		return;
}

//----------------------------------------------------------------------------

void	CPKFXScene::_UninstallFrameCollectors()
{
	if (m_GameThreadFrameCollector != null)
		m_GameThreadFrameCollector->ReleaseRenderedFrame();
	if (m_ParticleFrameCollector != null)
		m_ParticleFrameCollector->ReleaseRenderedFrame();

	if (m_GameThreadMediumCollection != null)
	{
		if (m_GameThreadFrameCollector != null)
			m_GameThreadFrameCollector->UninstallFromMediumCollection(m_GameThreadMediumCollection);
		if (m_ParticleFrameCollector != null)
			m_ParticleFrameCollector->UninstallFromMediumCollection(m_GameThreadMediumCollection);
	}
	if (m_ParticleMediumCollection != null)
	{
		if (m_ParticleFrameCollector != null)
			m_ParticleFrameCollector->UninstallFromMediumCollection(m_ParticleMediumCollection);
		if (m_GameThreadMediumCollection == null && m_GameThreadFrameCollector != null)
			m_GameThreadFrameCollector->UninstallFromMediumCollection(m_ParticleMediumCollection);
	}
}

//----------------------------------------------------------------------------

bool	CPKFXScene::_ResetParticleMediumCollections()
{
	PK_SCOPEDLOCK(m_BuildDrawCallsLock);
	if (m_ParticleMediumCollection != null)
		m_ParticleMediumCollection->UpdateFence();
	m_IsMediumCollectionInitialized = false;
#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)
	D3D12_Destroy();
#endif
	_UninstallFrameCollectors();
	PK_SAFE_DELETE(m_ParticleMediumCollection);
	PK_SAFE_DELETE(m_GameThreadMediumCollection);

	PK_SAFE_DELETE(m_GameThreadFrameCollector);
	PK_SAFE_DELETE(m_ParticleFrameCollector);
	FlushRetiredD3D12ResourcesIFN(false);

	// Remove the camera that are registered in the medium collection:
	m_SceneViews.Clear();

	// Do we need 2 separate medium collections?
	const bool		useMeshMedCol = m_WaitForUpdateOnRenderThread && !m_EnableRaycastCollisions;

	// If so, we need to delay the Unity callbacks to the next frame as the frame will be collected on a worker:
	//m_ParticleFrameCollector->SetDelayUnityCallbacks(useMeshMedCol);

	CParticleUpdateManager_Auto				*updateManagerAuto = null;
	CParticleSpatialStorageManager_Auto		*spatialManagerAuto = CParticleSpatialStorageManager_Auto::New();
	if (!PK_VERIFY(spatialManagerAuto != null))
		return false;

#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)
	m_EnableD3D12 = false;
	m_D3D12Ready = false;
	m_D3D12_Device = null;

	const bool			gpuSimRequested =	CRuntimeManager::Instance().m_PopcornFXRuntimeData != null &&
											CRuntimeManager::Instance().m_PopcornFXRuntimeData->m_GPUSimulation;
	ID3D12Device		*d3d12Device = CRuntimeManager::Instance().GetDeviceD3D12();
	// Without v8 the sim would run but the GPU-storage drawers could not record their copies.
	const bool			hasUnityD3D12v8 = CRuntimeManager::Instance().GetUnityGraphicsD3D12() != null;
	if (gpuSimRequested && d3d12Device != null && hasUnityD3D12v8)
	{
		m_EnableD3D12 = true;
		updateManagerAuto = CParticleUpdateManager_Auto::New(ContextD3D12);
		if (!PK_VERIFY(updateManagerAuto != null))
		{
			CLog::Log(PK_WARN, "CPKFXScene: could not create the D3D12 update manager, falling back to CPU simulation.");
			m_EnableD3D12 = false;
		}
	}
	else if (gpuSimRequested)
		CLog::Log(PK_WARN, "CPKFXScene: GPU simulation requested but unavailable (device: %d, IUnityGraphicsD3D12v8: %d), falling back to CPU simulation.", (int)(d3d12Device != null), (int)hasUnityD3D12v8);
#endif // (PK_PARTICLES_UPDATER_USE_D3D12 != 0)

	// medium collection for billboards, ribbons & triangles:
	// Careful: the collection takes ownership of both managers, but only once it exists.
	m_ParticleMediumCollection = PK_NEW(CParticleMediumCollection(this, updateManagerAuto, spatialManagerAuto));
	if (!PK_VERIFY(m_ParticleMediumCollection != null))
	{
		PK_SAFE_DELETE(updateManagerAuto);
		PK_SAFE_DELETE(spatialManagerAuto);
		return false;
	}
	m_ParticleMediumCollection->SetScene(this);

	// Hook the simulation dispatch fallback callback.
	// This forces layers with unsupported GPU renderers (light/sound/ribbon/triangle/decal) back onto the CPU.
	m_ParticleMediumCollection->SetSimDispatchFallbackOnCPUCallback(
		CParticleMediumCollection::CbSimDispatchFallbackOnCPU(&CPKFXScene::_SimDispatchFallbackOnCPU));

#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)
	// Bind the D3D12 context to the auto update manager now that the medium collection owns it.
	if (updateManagerAuto != null && m_EnableD3D12)
	{
		if (!D3D12_InitIFN(updateManagerAuto, spatialManagerAuto, D3D12TaskQueue_Particles))
		{
			CLog::Log(PK_WARN, "CPKFXScene: D3D12 GPU sim init failed, falling back to CPU simulation.");
			m_EnableD3D12 = false;
		}
	}
#endif // (PK_PARTICLES_UPDATER_USE_D3D12 != 0)

	// Initialize the billboards/ribbons frame collector:
	m_ParticleFrameCollector = PK_NEW(CUnityFrameCollector);
	if (!PK_VERIFY(m_ParticleFrameCollector != null))
		return false;

	CUnityFrameCollector::SFrameCollectorInit	init(	(1U << Renderer_Billboard) | (1U << Renderer_Ribbon) | (1U << Renderer_Triangle),
														CbNewBatchDrawer(this, &CPKFXScene::NewBatchDrawer),
														CbNewRendererCache(this, &CPKFXScene::NewRendererCache));
	PK_VERIFY(m_ParticleFrameCollector->Initialize(init));
	m_ParticleFrameCollector->SetGPUBillboarding(CRuntimeManager::Instance().m_PopcornFXRuntimeData->m_GPUBillboarding);

	// Initialize the meshes frame collector:
	m_GameThreadFrameCollector = PK_NEW(CUnityFrameCollector);
	if (!PK_VERIFY(m_GameThreadFrameCollector != null))
		return false;
	u32	enabledRenderer = (1U << Renderer_Mesh);
	if (CRuntimeManager::Instance().m_PopcornFXRuntimeData->m_LightRenderer)
		enabledRenderer = enabledRenderer | (1U << Renderer_Light);

	if(CRuntimeManager::Instance().m_PopcornFXRuntimeData->m_SoundRenderer)
		enabledRenderer = enabledRenderer | (1U << Renderer_Sound);

	if (CRuntimeManager::Instance().m_PopcornFXRuntimeData->m_DecalRenderer)
		enabledRenderer = enabledRenderer | (1U << Renderer_Decal);

	CUnityFrameCollector::SFrameCollectorInit	init_Meshes(enabledRenderer,
															CbNewBatchDrawer(this, &CPKFXScene::NewBatchDrawer_GameThread),
															CbNewRendererCache(this, &CPKFXScene::NewRendererCache));
	PK_VERIFY(m_GameThreadFrameCollector->Initialize(init_Meshes));

	m_ParticleFrameCollector->InstallToMediumCollection(m_ParticleMediumCollection);

	if (useMeshMedCol)
	{
		// Its own managers: m_ParticleMediumCollection already owns the pair built above, and the
		// default constructor would pick the D3D11 context (CParticleUpdateManager_Auto::New defaults
		// to it), silently dropping every GPU-hinted layer collected here back onto CPU simulation.
		CParticleUpdateManager_Auto				*gameThreadUpdateManagerAuto = null;
		CParticleSpatialStorageManager_Auto		*gameThreadSpatialManagerAuto = CParticleSpatialStorageManager_Auto::New();
		if (!PK_VERIFY(gameThreadSpatialManagerAuto != null))
			return false;

#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)
		if (m_EnableD3D12)
		{
			gameThreadUpdateManagerAuto = CParticleUpdateManager_Auto::New(ContextD3D12);
			if (!PK_VERIFY(gameThreadUpdateManagerAuto != null))
				CLog::Log(PK_WARN, "CPKFXScene: could not create the D3D12 update manager for the game thread collection, its layers will simulate on the CPU.");
		}
#endif // (PK_PARTICLES_UPDATER_USE_D3D12 != 0)

		// Initialize the mesh med col:
		m_GameThreadMediumCollection = PK_NEW(CParticleMediumCollection(this, gameThreadUpdateManagerAuto, gameThreadSpatialManagerAuto));
		if (!PK_VERIFY(m_GameThreadMediumCollection != null))
		{
			PK_SAFE_DELETE(gameThreadUpdateManagerAuto);
			PK_SAFE_DELETE(gameThreadSpatialManagerAuto);
			return false;
		}
		m_GameThreadMediumCollection->SetScene(this);

		// Same fallback as the particle collection: light, sound and decal renderers have no GPU
		// storage path, and this is the collection that owns them.
		m_GameThreadMediumCollection->SetSimDispatchFallbackOnCPUCallback(
			CParticleMediumCollection::CbSimDispatchFallbackOnCPU(&CPKFXScene::_SimDispatchFallbackOnCPU));

#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)
		if (gameThreadUpdateManagerAuto != null &&
			!D3D12_InitIFN(gameThreadUpdateManagerAuto, gameThreadSpatialManagerAuto, D3D12TaskQueue_GameThread))
			CLog::Log(PK_WARN, "CPKFXScene: D3D12 GPU sim init failed for the game thread collection, its layers will simulate on the CPU.");
#endif // (PK_PARTICLES_UPDATER_USE_D3D12 != 0)

		// Add collect frame callback on the last worker thread:
		m_ParticleMediumCollection->m_OnUpdateComplete += FastDelegate<void(CParticleMediumCollection*)>(this, &CPKFXScene::_CollectFrame);

		// Instal the game thread frame collector:
		m_GameThreadFrameCollector->InstallToMediumCollection(m_GameThreadMediumCollection);
		m_ParticleFrameCollector->InstallToMediumCollection(m_GameThreadMediumCollection);
	}
	else
	{
		// Instal the game thread frame collector:
		m_GameThreadFrameCollector->InstallToMediumCollection(m_ParticleMediumCollection);
	}
	if (m_MediumCollectionSettings.m_Initialized)
	{
		// Enable/Disable bounds
		m_ParticleMediumCollection->EnableBounds(m_MediumCollectionSettings.m_EnableDynamicEffectBounds);
		m_ParticleMediumCollection->AllowLocalizedPages(m_MediumCollectionSettings.m_EnableLocalizedPages);
		if (m_GameThreadMediumCollection != null)
		{
			m_GameThreadMediumCollection->EnableBounds(m_MediumCollectionSettings.m_EnableDynamicEffectBounds);
			m_GameThreadMediumCollection->AllowLocalizedPages(m_MediumCollectionSettings.m_EnableLocalizedPages);
		}

		// LOD
		LOD::SConfig	lodConfig = m_ParticleMediumCollection->LODConfig();
		lodConfig.m_MinDist = m_MediumCollectionSettings.m_LODMinDist;
		lodConfig.m_MaxDist = m_MediumCollectionSettings.m_LODMaxDist;
		lodConfig.m_MinMinDist = m_MediumCollectionSettings.m_LODMinMinDist;

		m_ParticleMediumCollection->SetLODConfig(&lodConfig);
		if (m_GameThreadMediumCollection != null)
			m_GameThreadMediumCollection->SetLODConfig(&lodConfig);
	}

	m_IsMediumCollectionInitialized = true;
	return true;
}

//----------------------------------------------------------------------------

void	CPKFXScene::_CollectFrame(CParticleMediumCollection *medCol)
{
	CRuntimeManager::Instance().AfterUpdate();
	(void)medCol;
	if (m_ParticleFrameCollector->CollectFrame())
	{
		//m_ParticleFrameCollector->CollectFrame(m_ParticleMediumCollection);
		//m_ParticleFrameCollector->CollectFrame(m_GameThreadMediumCollection);
	}
}

//----------------------------------------------------------------------------
//
//	RenderHelpers integration
//
//----------------------------------------------------------------------------

CRendererBatchDrawer	*CPKFXScene::NewBatchDrawer(ERendererClass rendererType, const PRendererCacheBase &rendererCache, bool gpuStorage)
{
	if (m_ParticleFrameCollector == null)
		return null;
	return m_ParticleFrameCollector->CreateBillboardingBatch(rendererType, rendererCache, gpuStorage);
}

//----------------------------------------------------------------------------

CRendererBatchDrawer	*CPKFXScene::NewBatchDrawer_GameThread(ERendererClass rendererType, const PRendererCacheBase &rendererCache, bool gpuStorage)
{
	if (m_GameThreadFrameCollector == null)
		return null;
	return m_GameThreadFrameCollector->CreateBillboardingBatch(rendererType, rendererCache, gpuStorage);
}

//----------------------------------------------------------------------------

PRendererCacheBase	CPKFXScene::NewRendererCache(const PRendererDataBase &renderer, const CParticleDescriptor *particleDesc)
{
	if (m_ParticleFrameCollector == null)
		return null;
	return m_ParticleFrameCollector->CreateRendererCache(renderer, particleDesc);
}

//----------------------------------------------------------------------------

bool	CPKFXScene::MeshRendererNeedsCPUStorage(const PopcornFX::SRendererDeclaration &decl)
{
	// Mesh ids and LODs would need a GPU compaction pass for per-submesh instance counts; the
	// vertex-animation and skeletal paths have no GPU-storage shader.
	return	decl.IsFeatureEnabled(BasicRendererProperties::SID_MeshAtlas()) ||
			decl.IsFeatureEnabled(BasicRendererProperties::SID_MeshLOD()) ||
			decl.IsFeatureEnabled(VertexAnimationRendererProperties::SID_VertexAnimation_Fluid()) ||
			decl.IsFeatureEnabled(VertexAnimationRendererProperties::SID_VertexAnimation_Soft()) ||
			decl.IsFeatureEnabled(VertexAnimationRendererProperties::SID_VertexAnimation_Rigid()) ||
			decl.IsFeatureEnabled(SkeletalAnimationTexture::SID_SkeletalAnimation());
}

//----------------------------------------------------------------------------

bool	CPKFXScene::_SimDispatchFallbackOnCPU(const PopcornFX::CParticleDescriptor *descriptor)
{
	const PopcornFX::SParticleDeclaration	&decl = descriptor->ParticleDeclaration();

	// Return true to force this layer to run on the CPU.
	if (!decl.m_LightRenderers.Empty() ||
		!decl.m_SoundRenderers.Empty() ||
		!decl.m_RibbonRenderers.Empty() ||
		!decl.m_TriangleRenderers.Empty() ||
		!decl.m_DecalRenderers.Empty())
		return true;

	// Meshes render from GPU storage, but only without the features listed above.
	for (const PRendererDataBase &renderer : descriptor->Renderers())
	{
		if (renderer == null || renderer->m_RendererType != Renderer_Mesh)
			continue;
		if (MeshRendererNeedsCPUStorage(renderer->m_Declaration))
			return true;
	}
	return false;
}

//----------------------------------------------------------------------------
// GPU storage batch registry
//----------------------------------------------------------------------------

#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)

void	CPKFXScene::RegisterGPUStorageBatch(CUnityGPUStorageBatch *batch)
{
	if (!PK_VERIFY(batch != null))
		return;
	{
		PK_SCOPEDLOCK(m_GPUStoragePendingRecordsLock);
		if (!m_GPUStorageRenderBatches.Contains(batch))
			PK_VERIFY(m_GPUStorageRenderBatches.PushBack(batch).Valid());
	}
	PK_SCOPEDLOCK(m_GPUStorageBatchesLock);
	// Setup may run on the render thread while another thread tears
	// down a previous instance, so guard against duplicate inserts.
	for (u32 i = 0; i < m_GPUStorageBatches.Count(); ++i)
	{
		if (m_GPUStorageBatches[i] == batch)
			return;
	}
	m_GPUStorageBatches.PushBack(batch);
}

//----------------------------------------------------------------------------

void	CPKFXScene::UnregisterGPUStorageBatch(CUnityGPUStorageBatch *batch)
{
	if (batch == null)
		return;
	{
		PK_SCOPEDLOCK(m_GPUStoragePendingRecordsLock);
		const CGuid	index = m_GPUStorageRenderBatches.IndexOf(batch);
		if (index.Valid())
			m_GPUStorageRenderBatches.Remove(index);
	}
	PK_SCOPEDLOCK(m_GPUStorageBatchesLock);
	for (u32 i = 0; i < m_GPUStorageBatches.Count(); ++i)
	{
		if (m_GPUStorageBatches[i] == batch)
		{
			m_GPUStorageBatches.Remove(i);
			return;
		}
	}
}

//----------------------------------------------------------------------------

void	CPKFXScene::ConfigureGPUStorageBatchesIFN()
{
	// Walk the registry on the main thread and let each batch reconfigure its
	// Unity-side buffers (ComputeBuffer ctor / Material setters are main thread only)
	PK_ASSERT(CCurrentThread::IsMainThread());
	PK_SCOPEDLOCK(m_GPUStorageBatchesLock);
	const u32	count = m_GPUStorageBatches.Count();
	for (u32 i = 0; i < count; ++i)
	{
		CUnityGPUStorageBatch	*batch = m_GPUStorageBatches[i];
		if (batch == null)
			continue;
		batch->MainThreadConfigureIFN();
	}
}

//----------------------------------------------------------------------------

void	CPKFXScene::QueueGPUStorageRecord(CUnityGPUStorageBatch *batch)
{
	PK_SCOPEDLOCK(m_GPUStoragePendingRecordsLock);
	if (!m_GPUStoragePendingRecords.Contains(batch))
		PK_VERIFY(m_GPUStoragePendingRecords.PushBack(batch).Valid());
}

//----------------------------------------------------------------------------

void	CPKFXScene::DequeueGPUStorageRecord(CUnityGPUStorageBatch *batch)
{
	PK_SCOPEDLOCK(m_GPUStoragePendingRecordsLock);
	const CGuid	index = m_GPUStoragePendingRecords.IndexOf(batch);
	if (index.Valid())
		m_GPUStoragePendingRecords.Remove(index);
}

//----------------------------------------------------------------------------

void	CPKFXScene::RecordGPUStorageBatchesIFN()
{
	// Also blocks DequeueGPUStorageRecord while recording
	PK_SCOPEDLOCK(m_GPUStoragePendingRecordsLock);

	_D3D12_SubmitUpToPendingMirrors();

	u64	submittedMarks[__D3D12TaskQueue_Count];
	for (u32 q = 0; q < __D3D12TaskQueue_Count; ++q)
		submittedMarks[q] = D3D12_SubmittedTaskMark(static_cast<ED3D12TaskQueue>(q));

	// Before recording: a batch emitted this frame still has its pending record and is skipped
	for (CUnityGPUStorageBatch *batch : m_GPUStorageRenderBatches)
		batch->RenderThreadClearIFN();

	u32	stillPendingCount = 0;
	for (u32 i = 0; i < m_GPUStoragePendingRecords.Count(); ++i)
	{
		CUnityGPUStorageBatch	*batch = m_GPUStoragePendingRecords[i];
		if (batch->RenderThreadRecordIFN(TMemoryView<const u64>(submittedMarks)))
			m_GPUStoragePendingRecords[stillPendingCount++] = batch;
	}
	PK_VERIFY(m_GPUStoragePendingRecords.Resize(stillPendingCount));
}

//----------------------------------------------------------------------------

void	CPKFXScene::_D3D12_SubmitUpToPendingMirrors()
{
	// A later frame's sim must not run before a pending mirror's copies: submit up to the newest mirror only
	bool	hasMirror[__D3D12TaskQueue_Count] = {};
	u64		newestMirrorMark[__D3D12TaskQueue_Count] = {};
	for (CUnityGPUStorageBatch *batch : m_GPUStoragePendingRecords)
	{
		u32	queue = 0;
		u64	mirrorMark = 0;
		if (batch->PendingMirrorTaskMark(queue, mirrorMark) && PK_VERIFY(queue < __D3D12TaskQueue_Count))
		{
			newestMirrorMark[queue] = hasMirror[queue] ? PKMax(newestMirrorMark[queue], mirrorMark) : mirrorMark;
			hasMirror[queue] = true;
		}
	}
	for (u32 q = 0; q < __D3D12TaskQueue_Count; ++q)
		D3D12_SubmitSimCommandListsUpTo(static_cast<ED3D12TaskQueue>(q), hasMirror[q] ? newestMirrorMark[q] : ~0ULL);
}

//----------------------------------------------------------------------------

void	CPKFXScene::DropGPUStorageRecordsIFN()
{
	PK_SCOPEDLOCK(m_GPUStoragePendingRecordsLock);
	for (CUnityGPUStorageBatch *batch : m_GPUStoragePendingRecords)
		batch->DropPendingRecord();
	m_GPUStoragePendingRecords.Clear();
}

//----------------------------------------------------------------------------

static const u32	kRetiredD3D12FallbackFrameDelay = 4;

//----------------------------------------------------------------------------

void	CPKFXScene::RetireD3D12Resource(ID3D12Resource *resource)
{
	if (resource == null)
		return;

	IUnityGraphicsD3D12v8	*unityD3D12 = CRuntimeManager::Instance().GetUnityGraphicsD3D12();

	PK_SCOPEDLOCK(m_RetiredD3D12ResourcesLock);

	SRetiredD3D12Resource	retired;

	retired.m_Resource = resource;
	retired.m_RetiredFrame = m_D3D12RetireFrame;
	retired.m_FenceValue = (unityD3D12 != null) ? unityD3D12->GetNextFrameFenceValue() : 0;
	if (!PK_VERIFY(m_RetiredD3D12Resources.PushBack(retired).Valid()))
		resource->Release();	// cannot track it: better released too early than leaked
}

//----------------------------------------------------------------------------

void	CPKFXScene::FlushRetiredD3D12ResourcesIFN(bool force)
{
	IUnityGraphicsD3D12v8	*unityD3D12 = CRuntimeManager::Instance().GetUnityGraphicsD3D12();
	ID3D12Fence				*frameFence = (unityD3D12 != null) ? unityD3D12->GetFrameFence() : null;
	const u64				completedFenceValue = (frameFence != null) ? frameFence->GetCompletedValue() : 0;

	PK_SCOPEDLOCK(m_RetiredD3D12ResourcesLock);

	++m_D3D12RetireFrame;
	for (u32 i = m_RetiredD3D12Resources.Count(); i-- > 0; )
	{
		const SRetiredD3D12Resource	&retired = m_RetiredD3D12Resources[i];
		const bool	gpuDone = (frameFence != null && retired.m_FenceValue != 0) ?
								completedFenceValue >= retired.m_FenceValue :
								m_D3D12RetireFrame - retired.m_RetiredFrame >= kRetiredD3D12FallbackFrameDelay;
		if (!force && !gpuDone)
			continue;
		m_RetiredD3D12Resources[i].m_Resource->Release();
		m_RetiredD3D12Resources.Remove(i);
	}
}

//----------------------------------------------------------------------------

void	CPKFXScene::InvalidateGPUStorageBatchBuffers(int managedRendererGUID)
{
	PK_SCOPEDLOCK(m_GPUStorageBatchesLock);
	for (u32 i = 0; i < m_GPUStorageBatches.Count(); ++i)
	{
		CUnityGPUStorageBatch	*batch = m_GPUStorageBatches[i];
		if (batch != null && batch->ManagedRendererGUID() == managedRendererGUID)
		{
			batch->InvalidateConfiguredBuffers();
			return;
		}
	}
}

#endif // (PK_PARTICLES_UPDATER_USE_D3D12 != 0)

//----------------------------------------------------------------------------

#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)
#if defined(PK_DURANGO) || defined(PK_SCARLETT)
#	define	PK_UNITY_IID_PPV_ARGS(ppType) IID_GRAPHICS_PPV_ARGS(ppType)
#else
#	define	PK_UNITY_IID_PPV_ARGS(ppType) IID_PPV_ARGS(ppType)
#endif

bool	CPKFXScene::D3D12_InitIFN(PopcornFX::CParticleUpdateManager_Auto *updateManagerAuto, PopcornFX::CParticleSpatialStorageManager_Auto *spatialManagerAuto, ED3D12TaskQueue taskQueue)
{
	PK_ASSERT(updateManagerAuto != null);
	PK_ASSERT(spatialManagerAuto != null);
	PK_ASSERT(m_EnableD3D12);

	// No early-out on m_D3D12Ready: each medium collection owns its own auto update manager, and
	// every one of them has to get the context bound. Rebinding the same device on the globally
	// shared GPU resource handlers is a no-op (CResourceHandler*GPU_D3D12::BindD3D12 early-outs).
	ID3D12Device	*device = CRuntimeManager::Instance().GetDeviceD3D12();
	if (!PK_VERIFY(device != null))
		return false;

	// Fetch the D3D12 updater owned by the auto manager
	PopcornFX::CParticleUpdateManager_D3D12	*updateManager_D3D12 = updateManagerAuto->GetUpdateManager_GPU<PopcornFX::CParticleUpdateManager_D3D12>();
	if (!PK_VERIFY(updateManager_D3D12 != null))
		return false;

	// Bind the D3D12 spatial storage manager to the updater
	PopcornFX::CParticleSpatialStorageManager_D3D12	*spatialManager_D3D12 = spatialManagerAuto->GetSpatialStorageManager_D3D12();
	if (!PK_VERIFY(spatialManager_D3D12 != null && spatialManager_D3D12->BindUpdaterD3D12(updateManager_D3D12)))
		return false;

	// Build the D3D12 context and bind it to the update manager.
	// Unity owns the D3D12 device and direct command queue; we submit sim command-lists there from the render thread.
	const D3D12_COMMAND_LIST_TYPE	queueType = D3D12_COMMAND_LIST_TYPE_DIRECT;

	if (m_D3D12_TimestampFrequency == 0)
	{
		D3D12_COMMAND_QUEUE_DESC	queueDesc = {};
		queueDesc.Type = queueType;
		ID3D12CommandQueue			*probeQueue = null;
		if (SUCCEEDED(device->CreateCommandQueue(&queueDesc, PK_UNITY_IID_PPV_ARGS(&probeQueue))) && probeQueue != null)
		{
			if (FAILED(probeQueue->GetTimestampFrequency(&m_D3D12_TimestampFrequency)))
				m_D3D12_TimestampFrequency = 0;
			probeQueue->Release();
		}
	}

	const PopcornFX::CParticleUpdateManager_D3D12::CbEnqueueTask	enqueueTask = (taskQueue == D3D12TaskQueue_GameThread) ?
		PopcornFX::CParticleUpdateManager_D3D12::CbEnqueueTask(this, &CPKFXScene::D3D12_EnqueueGameThreadTask) :
		PopcornFX::CParticleUpdateManager_D3D12::CbEnqueueTask(this, &CPKFXScene::D3D12_EnqueueTask);
	const PopcornFX::SD3D12Context	context(	device,							// Device used by the runtime to allocate resources
												&D3D12SerializeRootSignature,	// Required to link internal kernels (exported by d3d12.dll)
												enqueueTask,
												queueType,
												m_D3D12_TimestampFrequency);

	if (!PK_VERIFY(updateManager_D3D12->BindContext(context)))
		return false;

	m_D3D12_Device = device;
	m_D3D12Ready = true;
	return true;
}

//----------------------------------------------------------------------------

void	CPKFXScene::_D3D12_UnbindCollection(PopcornFX::CParticleMediumCollection *collection)
{
	if (collection == null)
		return;
	PopcornFX::CParticleUpdateManager	*abstractUpdateManager = collection->UpdateManager();
	if (abstractUpdateManager == null ||
		abstractUpdateManager->UpdateClass() != PopcornFX::CParticleUpdateManager_Auto::DefaultUpdateClass())
		return;
	PopcornFX::CParticleUpdateManager_Auto	*autoMgr = static_cast<PopcornFX::CParticleUpdateManager_Auto*>(abstractUpdateManager);
	PopcornFX::CParticleUpdateManager_D3D12	*d3d12Mgr = autoMgr->GetUpdateManager_GPU<PopcornFX::CParticleUpdateManager_D3D12>();
	if (d3d12Mgr != null)
		d3d12Mgr->UnbindContext();
}

//----------------------------------------------------------------------------

static const DWORD	kD3D12IdleWaitTimeoutMs = 2000;

static void	_D3D12_WaitForQueueIdle(ID3D12Device *device, ID3D12CommandQueue *commandQueue)
{
	if (device == null || commandQueue == null)
		return;
	ID3D12Fence	*fence = null;
	if (FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, PK_UNITY_IID_PPV_ARGS(&fence))))
		return;
	HANDLE	event = CreateEventA(null, FALSE, FALSE, null);
	if (event != null &&
		SUCCEEDED(commandQueue->Signal(fence, 1)) &&
		fence->GetCompletedValue() < 1 &&
		SUCCEEDED(fence->SetEventOnCompletion(1, event)) &&
		WaitForSingleObject(event, kD3D12IdleWaitTimeoutMs) != WAIT_OBJECT_0)
		CLog::Log(PK_WARN, "CPKFXScene: timed out waiting for the GPU before releasing D3D12 resources");
	if (event != null)
		CloseHandle(event);
	fence->Release();
}

//----------------------------------------------------------------------------

void	CPKFXScene::D3D12_Destroy()
{
	// Submit to close any pending task to exit cleanly, threadsafe: Ok to call from mainthread
	D3D12_SubmitSimCommandLists();
	{
		IUnityGraphicsD3D12v8	*unityD3D12 = CRuntimeManager::Instance().GetUnityGraphicsD3D12();
		_D3D12_WaitForQueueIdle(m_D3D12_Device, unityD3D12 != null ? unityD3D12->GetCommandQueue() : null);
	}

	_D3D12_UnbindCollection(m_ParticleMediumCollection);
	_D3D12_UnbindCollection(m_GameThreadMediumCollection);

	// D3D12_SubmitSimCommandLists already cleared the queue, but take the lock
	// once more in case a worker thread enqueued a task between submit and now.
	{
		PK_SCOPEDLOCK(m_D3D12_Tasks_Lock);
		for (SD3D12TaskQueue &queue : m_D3D12_TaskQueues)
		{
			queue.m_PendingTasks.Clear();
			queue.m_SubmittedCount = queue.m_EnqueuedCount;
		}
	}
	FlushRetiredD3D12ResourcesIFN(false);
	m_D3D12_Device = null;
	m_D3D12Ready = false;
}

//----------------------------------------------------------------------------
// Called from SDK worker threads: just queue the task; submission happens on the render thread.
void	CPKFXScene::D3D12_EnqueueTask(const PopcornFX::PParticleUpdaterTaskD3D12 &task)
{
	_D3D12_EnqueueTask(D3D12TaskQueue_Particles, task);
}

//----------------------------------------------------------------------------

void	CPKFXScene::D3D12_EnqueueGameThreadTask(const PopcornFX::PParticleUpdaterTaskD3D12 &task)
{
	_D3D12_EnqueueTask(D3D12TaskQueue_GameThread, task);
}

//----------------------------------------------------------------------------

void	CPKFXScene::_D3D12_EnqueueTask(ED3D12TaskQueue queue, const PopcornFX::PParticleUpdaterTaskD3D12 &task)
{
	PK_ASSERT(m_EnableD3D12);
	if (!m_D3D12Ready)
		return;
	PK_ASSERT(task != null);
	PK_SCOPEDLOCK(m_D3D12_Tasks_Lock);
	SD3D12TaskQueue	&taskQueue = m_D3D12_TaskQueues[queue];
	if (PK_VERIFY(taskQueue.m_PendingTasks.PushBack(task).Valid()))
		++taskQueue.m_EnqueuedCount;
}

//----------------------------------------------------------------------------

u64	CPKFXScene::D3D12_EnqueuedTaskMark(ED3D12TaskQueue queue)
{
	PK_SCOPEDLOCK(m_D3D12_Tasks_Lock);
	return m_D3D12_TaskQueues[queue].m_EnqueuedCount;
}

//----------------------------------------------------------------------------

u64	CPKFXScene::D3D12_SubmittedTaskMark(ED3D12TaskQueue queue)
{
	PK_SCOPEDLOCK(m_D3D12_Tasks_Lock);
	return m_D3D12_TaskQueues[queue].m_SubmittedCount;
}

//----------------------------------------------------------------------------

void	CPKFXScene::D3D12_SubmitSimCommandLists()
{
	for (u32 q = 0; q < __D3D12TaskQueue_Count; ++q)
		D3D12_SubmitSimCommandListsUpTo(static_cast<ED3D12TaskQueue>(q), ~0ULL);
}

//----------------------------------------------------------------------------

void	CPKFXScene::D3D12_SubmitSimCommandListsUpTo(ED3D12TaskQueue queue, u64 taskMark)
{
	if (!m_D3D12Ready)
		return;

	IUnityGraphicsD3D12v8	*unityD3D12 = CRuntimeManager::Instance().GetUnityGraphicsD3D12();
	if (unityD3D12 == null)
		return;
	ID3D12CommandQueue		*commandQueue = unityD3D12->GetCommandQueue();
	if (commandQueue == null)
		return;

	PK_SCOPEDLOCK(m_D3D12_Tasks_Lock);
	// Even when bounded to nothing: submission is on schedule, not starved
	m_D3D12_FramesSinceSubmit = 0;

	SD3D12TaskQueue	&taskQueue = m_D3D12_TaskQueues[queue];
	PK_ASSERT(taskQueue.m_SubmittedCount + taskQueue.m_PendingTasks.Count() == taskQueue.m_EnqueuedCount);
	if (taskMark <= taskQueue.m_SubmittedCount)
		return;
	const u32	taskCount = (u32)PKMin<u64>(taskQueue.m_PendingTasks.Count(), taskMark - taskQueue.m_SubmittedCount);
	if (taskCount == 0)
		return;
	for (u32 i = 0; i < taskCount; ++i)
		taskQueue.m_PendingTasks[i]->Execute(commandQueue);	// ExecuteCommandLists + fence signal internally
	if (taskCount == taskQueue.m_PendingTasks.Count())
		taskQueue.m_PendingTasks.Clear();
	else
		taskQueue.m_PendingTasks.Remove_AndKeepOrder(0, taskCount);
	taskQueue.m_SubmittedCount += taskCount;
}

//----------------------------------------------------------------------------

void	CPKFXScene::D3D12_SubmitIfStarvedIFN()
{
	static const u32	kMaxFramesWithoutSubmit = 2;
	PK_STATIC_ASSERT(kMaxFramesWithoutSubmit + 2 <= SCommandBufferPool_D3D12::kMaxCommandBuffers);

	if (!m_D3D12Ready)
		return;
	{
		PK_SCOPEDLOCK(m_D3D12_Tasks_Lock);
		if (++m_D3D12_FramesSinceSubmit <= kMaxFramesWithoutSubmit)
			return;
	}
	PK_SCOPEDLOCK(m_GPUStoragePendingRecordsLock);
	_D3D12_SubmitUpToPendingMirrors();
}

#endif // (PK_PARTICLES_UPDATER_USE_D3D12 != 0)

//----------------------------------------------------------------------------
__PK_API_END
