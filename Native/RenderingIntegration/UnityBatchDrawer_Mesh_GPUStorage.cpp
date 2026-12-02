//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL. All Rights Reserved.
// https://www.popcornfx.com/terms-and-conditions/
//----------------------------------------------------------------------------

#include "precompiled.h"
#include "UnityBatchDrawer_Mesh_GPUStorage.h"

#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)

#include <pk_render_helpers/include/render_features/rh_features_basic.h>
#include <pk_render_helpers/include/draw_requests/rh_draw_requests.h>
#include <pk_particles/include/ps_stream_to_render.h>
#include <NativeToManaged.h>

__PK_API_BEGIN
//----------------------------------------------------------------------------

CUnityBatchDrawer_Mesh_GPUStorage::CUnityBatchDrawer_Mesh_GPUStorage()
{
}

//----------------------------------------------------------------------------

CUnityBatchDrawer_Mesh_GPUStorage::~CUnityBatchDrawer_Mesh_GPUStorage()
{
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Mesh_GPUStorage::Setup(const CRendererDataBase *renderer,
												 const CParticleRenderMedium *owner,
												 const PopcornFX::CFrameCollector *fc,
												 const CStringId &storageClass)
{
	if (!CRendererBatchJobs_Mesh_GPUBB::Setup(renderer, owner, fc, storageClass))
		return false;

	CUnityRendererCache	*cache = static_cast<CUnityRendererCache *>(renderer->m_RendererCache.Get());

	// CPKFXScene::MeshRendererNeedsCPUStorage is supposed to keep these layers on the CPU updater:
	// reaching here means it did not, and drawing them would put every particle on submesh 0.
	if (m_HasMeshIDs || m_HasMeshLODs)
	{
		CLog::Log(PK_ERROR, "CUnityBatchDrawer_Mesh_GPUStorage::Setup: mesh atlases and mesh LODs are not supported on GPU-simulated layers, this renderer will not be drawn");
		if (cache != null)
			cache->m_ReadyForRender = false;
		return false;
	}

	owner->m_OnRenderMediumActiveStateChanged += FastDelegate<void(CParticleRenderMedium*, bool)>(this, &CUnityBatchDrawer_Mesh_GPUStorage::_OnRenderMediumActiveStateChanged);

	SMeshRendererDesc	desc;
	if (cache != null)
		cache->GetRendererInfo(desc);
	desc.m_GPUStorage = ManagedBool_True;
	desc.m_UID = renderer->m_Declaration.m_RendererUID;

	m_ManagedRendererGUID = ::OnSetupNewMeshRendererGPU(&desc, 0);

	u32		totalMeshCount = 0;
	if (m_ManagedRendererGUID < 0 ||
		cache == null ||
		!_FillCacheMeshCounts(*cache, totalMeshCount) ||
		!_GPUStorageSetup(m_ManagedRendererGUID, totalMeshCount))
	{
		CLog::Log(PK_ERROR, "CUnityBatchDrawer_Mesh_GPUStorage::Setup: managed setup failed");
		if (cache != null)
			cache->m_ReadyForRender = false;
		return false;
	}
	return true;
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Mesh_GPUStorage::_FillCacheMeshCounts(CUnityRendererCache &cache, u32 &outTotalMeshCount)
{
	const s32	meshLODsCount = ::OnGetMeshLODsCount(m_ManagedRendererGUID);

	if (meshLODsCount <= 0)
	{
		CLog::Log(PK_ERROR, "CUnityBatchDrawer_Mesh_GPUStorage::Setup: managed renderer %d reports no mesh LOD", m_ManagedRendererGUID);
		return false;
	}
	if (!PK_VERIFY(cache.m_PerLODMeshCount.Resize(meshLODsCount)))
		return false;

	u32		totalMeshCount = 0;
	for (s32 lodIdx = 0; lodIdx < meshLODsCount; ++lodIdx)
	{
		const s32	meshCount = ::OnGetMeshCount(m_ManagedRendererGUID, lodIdx);
		if (meshCount < 0)
		{
			CLog::Log(PK_ERROR, "CUnityBatchDrawer_Mesh_GPUStorage::Setup: managed renderer %d reports no mesh for LOD %d", m_ManagedRendererGUID, (int)lodIdx);
			return false;
		}
		cache.m_PerLODMeshCount[lodIdx] = (u32)meshCount;
		totalMeshCount += (u32)meshCount;
	}
	if (totalMeshCount == 0)
	{
		CLog::Log(PK_ERROR, "CUnityBatchDrawer_Mesh_GPUStorage::Setup: managed renderer %d has no submesh", m_ManagedRendererGUID);
		return false;
	}

	if (!PK_VERIFY(cache.m_SubMeshBounds.Resize(totalMeshCount)))
		return false;
	cache.m_GlobalMeshBounds.Degenerate();
	for (u32 iMesh = 0; iMesh < totalMeshCount; ++iMesh)
	{
		CAABB	bb = CAABB::DEGENERATED;

		::OnGetMeshBounds(m_ManagedRendererGUID, iMesh, &bb);
		cache.m_SubMeshBounds[iMesh] = bb;
		cache.m_GlobalMeshBounds.Add(bb);
	}
	outTotalMeshCount = totalMeshCount;
	return true;
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Mesh_GPUStorage::AreRenderersCompatible(const PopcornFX::CRendererDataBase *rendererA,
																  const PopcornFX::CRendererDataBase *rendererB) const
{
	if (!CRendererBatchJobs_Mesh_GPUBB::AreRenderersCompatible(rendererA, rendererB))
		return false;

	const CUnityRendererCache	*cacheA = static_cast<const CUnityRendererCache *>(rendererA->m_RendererCache.Get());
	const CUnityRendererCache	*cacheB = static_cast<const CUnityRendererCache *>(rendererB->m_RendererCache.Get());
	if (cacheA == cacheB)
		return true;
	if (cacheA == null || cacheB == null)
		return false;
	return *cacheA == *cacheB;
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Mesh_GPUStorage::_ResolveFieldStreams(const Drawers::SBase_DrawRequest		*dr,
																const CParticleStreamToRender_D3D12		*stream,
																SGPUStorageFieldOffsets					&outFields) const
{
	const Drawers::SMesh_BillboardingRequest	&bbReq = static_cast<const Drawers::SMesh_DrawRequest*>(dr)->m_BB;

	outFields.m_PositionOffset		= _FieldStream(stream, bbReq.m_PositionStreamId);
	outFields.m_SizeOffset			= -1;
	outFields.m_Size2Offset			= -1;
	outFields.m_RotationOffset		= -1;
	outFields.m_AxisOffset			= -1;
	outFields.m_Axis1Offset			= -1;
	outFields.m_ColorOffset			= _FieldStream(stream, bbReq.StreamId(BasicRendererProperties::SID_Diffuse_DiffuseColor()), bbReq.StreamId(BasicRendererProperties::SID_Diffuse_Color()));
	const CGuid	emissiveStreamId = bbReq.StreamId(BasicRendererProperties::SID_Emissive_EmissiveColor());
	outFields.m_EmissiveOffset		= _FieldStream(stream, emissiveStreamId);
	outFields.m_AlphaCursorOffset	= _FieldStream(stream, bbReq.StreamId(BasicRendererProperties::SID_AlphaRemap_Cursor()));
	outFields.m_TextureIdOffset		= _FieldStream(stream, bbReq.StreamId(BasicRendererProperties::SID_Atlas_TextureID()));
	outFields.m_UVScaleOffset		= _FieldStream(stream, bbReq.StreamId(BasicRendererProperties::SID_TransformUVs_UVScale()));
	outFields.m_UVOffsetOffset		= _FieldStream(stream, bbReq.StreamId(BasicRendererProperties::SID_TransformUVs_UVOffset()));
	outFields.m_UVRotateOffset		= _FieldStream(stream, bbReq.StreamId(BasicRendererProperties::SID_TransformUVs_UVRotate()));
	outFields.m_ScaleOffset			= _FieldStream(stream, bbReq.m_ScaleStreamId);
	outFields.m_OrientationOffset	= _FieldStream(stream, bbReq.m_OrientationStreamId);
	outFields.m_EnabledOffset		= _FieldStream(stream, bbReq.m_EnabledStreamId);
	outFields.m_Flags				= (bbReq.m_ScaleFloat3 ? GPUStorageFlags::ScaleFloat3 : 0) |
									  (_StreamIsFloat3(stream, emissiveStreamId) ? GPUStorageFlags::EmissiveFloat3 : 0);
	return true;
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Mesh_GPUStorage::AllocBuffers(PopcornFX::SRenderContext &ctx)
{
	(void)ctx;
	// Real alloc made in main thread by CPKFXScene::ConfigureGPUStorageBatchesIFN
	return true;
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Mesh_GPUStorage::CanRender(PopcornFX::SRenderContext &ctx) const
{
	(void)ctx;
	return m_ManagedRendererGUID >= 0;
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Mesh_GPUStorage::MapBuffers(PopcornFX::SRenderContext &ctx)
{
	(void)ctx;
	return true;
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Mesh_GPUStorage::UnmapBuffers(PopcornFX::SRenderContext &ctx)
{
	(void)ctx;
	return true;
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Mesh_GPUStorage::LaunchCustomTasks(PopcornFX::SRenderContext &ctx)
{
	(void)ctx;
	return true;
}

//----------------------------------------------------------------------------

void	CUnityBatchDrawer_Mesh_GPUStorage::BeginFrame(PopcornFX::SRenderContext &ctx)
{
	(void)ctx;
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Mesh_GPUStorage::EmitDrawCall(PopcornFX::SRenderContext &ctx, const PopcornFX::SDrawCallDesc &toEmit)
{
	(void)ctx;
	return _GPUStorageEmitDrawCall(toEmit);
}

//----------------------------------------------------------------------------

void	CUnityBatchDrawer_Mesh_GPUStorage::Destroy()
{
	_GPUStorageDestroy();
}

//----------------------------------------------------------------------------
__PK_API_END

#endif // (PK_PARTICLES_UPDATER_USE_D3D12 != 0)
