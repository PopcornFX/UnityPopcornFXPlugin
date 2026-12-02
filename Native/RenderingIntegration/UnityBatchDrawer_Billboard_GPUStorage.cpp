//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL. All Rights Reserved.
// https://www.popcornfx.com/terms-and-conditions/
//----------------------------------------------------------------------------

#include "precompiled.h"
#include "UnityBatchDrawer_Billboard_GPUStorage.h"

#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)

#include <pk_render_helpers/include/render_features/rh_features_basic.h>
#include <pk_render_helpers/include/draw_requests/rh_draw_requests.h>
#include <pk_particles/include/ps_stream_to_render.h>
#include <NativeToManaged.h>

__PK_API_BEGIN
//----------------------------------------------------------------------------

CUnityBatchDrawer_Billboard_GPUStorage::CUnityBatchDrawer_Billboard_GPUStorage()
{
}

//----------------------------------------------------------------------------

CUnityBatchDrawer_Billboard_GPUStorage::~CUnityBatchDrawer_Billboard_GPUStorage()
{
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Billboard_GPUStorage::Setup(const CRendererDataBase *renderer,
													  const CParticleRenderMedium *owner,
													  const PopcornFX::CFrameCollector *fc,
													  const CStringId &storageClass)
{
	if (!CRendererBatchJobs_Billboard_GPUBB::Setup(renderer, owner, fc, storageClass))
		return false;
	owner->m_OnRenderMediumActiveStateChanged += FastDelegate<void(CParticleRenderMedium*, bool)>(this, &CUnityBatchDrawer_Billboard_GPUStorage::_OnRenderMediumActiveStateChanged);

	SPopcornRendererDesc	desc;
	CUnityRendererCache		*cache = static_cast<CUnityRendererCache *>(renderer->m_RendererCache.Get());
	if (cache != null)
		cache->GetRendererInfo(desc);
	desc.m_GPUStorage = ManagedBool_True;
	{
		const SBillboardRendererDeclaration	&decl = static_cast<const CRendererDataBillboard*>(renderer)->m_RendererDeclaration;
		desc.m_BillboardMode = (int)decl.GetPropertyValue_Enum<EBillboardMode>(BasicRendererProperties::SID_BillboardingMode(), BillboardMode_ScreenAligned);
		desc.m_UID = decl.m_RendererUID;
	}

	if (!_GPUStorageSetup(::OnSetupNewBillboardRendererGPU(&desc, 0), 1))
	{
		CLog::Log(PK_ERROR, "CUnityBatchDrawer_Billboard_GPUStorage::Setup: managed setup failed");
		return false;
	}
	return true;
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Billboard_GPUStorage::AreRenderersCompatible(const PopcornFX::CRendererDataBase *rendererA,
																	   const PopcornFX::CRendererDataBase *rendererB) const
{
	if (!CRendererBatchJobs_Billboard_GPUBB::AreRenderersCompatible(rendererA, rendererB))
		return false;

	const CUnityRendererCache	*cacheA = static_cast<const CUnityRendererCache *>(rendererA->m_RendererCache.Get());
	const CUnityRendererCache	*cacheB = static_cast<const CUnityRendererCache *>(rendererB->m_RendererCache.Get());
	if (cacheA != cacheB)
	{
		if (cacheA == null || cacheB == null)
			return false;
		if (!(*cacheA == *cacheB))
			return false;
	}

	const SBillboardRendererDeclaration	&declA = static_cast<const CRendererDataBillboard*>(rendererA)->m_RendererDeclaration;
	const SBillboardRendererDeclaration	&declB = static_cast<const CRendererDataBillboard*>(rendererB)->m_RendererDeclaration;
	const EBillboardMode	modeA = declA.GetPropertyValue_Enum<EBillboardMode>(BasicRendererProperties::SID_BillboardingMode(), BillboardMode_ScreenAligned);
	const EBillboardMode	modeB = declB.GetPropertyValue_Enum<EBillboardMode>(BasicRendererProperties::SID_BillboardingMode(), BillboardMode_ScreenAligned);
	return modeA == modeB;
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Billboard_GPUStorage::_ResolveFieldStreams(	const Drawers::SBase_DrawRequest		*dr,
																		const CParticleStreamToRender_D3D12		*stream,
																		SGPUStorageFieldOffsets					&outFields) const
{
	const Drawers::SBillboard_BillboardingRequest	&bbReq = static_cast<const Drawers::SBillboard_DrawRequest*>(dr)->m_BB;

	outFields.m_PositionOffset		= _FieldStream(stream, bbReq.m_PositionStreamId);
	outFields.m_SizeOffset			= _FieldStream(stream, bbReq.m_SizeStreamId);
	outFields.m_Size2Offset			= bbReq.m_SizeFloat2 ? _FieldStream(stream, bbReq.m_SizeStreamId) : -1;
	outFields.m_RotationOffset		= _FieldStream(stream, bbReq.m_RotationStreamId);
	outFields.m_AxisOffset			= _FieldStream(stream, bbReq.m_Axis0StreamId);
	outFields.m_Axis1Offset			= _FieldStream(stream, bbReq.m_Axis1StreamId);
	outFields.m_ColorOffset			= _FieldStream(stream, bbReq.StreamId(BasicRendererProperties::SID_Diffuse_DiffuseColor()), bbReq.StreamId(BasicRendererProperties::SID_Diffuse_Color()));
	const CGuid	emissiveStreamId = bbReq.StreamId(BasicRendererProperties::SID_Emissive_EmissiveColor());
	outFields.m_EmissiveOffset		= _FieldStream(stream, emissiveStreamId);
	outFields.m_AlphaCursorOffset	= _FieldStream(stream, bbReq.StreamId(BasicRendererProperties::SID_AlphaRemap_Cursor()));
	outFields.m_TextureIdOffset		= _FieldStream(stream, bbReq.m_TextureIdStreamId);
	outFields.m_UVScaleOffset		= _FieldStream(stream, bbReq.StreamId(BasicRendererProperties::SID_TransformUVs_UVScale()));
	outFields.m_UVOffsetOffset		= _FieldStream(stream, bbReq.StreamId(BasicRendererProperties::SID_TransformUVs_UVOffset()));
	outFields.m_UVRotateOffset		= _FieldStream(stream, bbReq.StreamId(BasicRendererProperties::SID_TransformUVs_UVRotate()));
	outFields.m_ScaleOffset			= -1;
	outFields.m_OrientationOffset	= -1;
	outFields.m_EnabledOffset		= _FieldStream(stream, bbReq.m_EnabledStreamId);
	outFields.m_Flags				= _StreamIsFloat3(stream, emissiveStreamId) ? GPUStorageFlags::EmissiveFloat3 : 0;
	return true;
}

//----------------------------------------------------------------------------

void	CUnityBatchDrawer_Billboard_GPUStorage::_ResolveBatchConstants(const Drawers::SBase_DrawRequest *firstDr, SBatchConstants &outConstants) const
{
	const Drawers::SBillboard_BillboardingRequest	&bbReq = static_cast<const Drawers::SBillboard_DrawRequest*>(firstDr)->m_BB;

	// Matches the CPU vertex-billboarder GPU drawer's CBilboard_Exec_BillboardInfo::SBillboardInfo
	outConstants = SBatchConstants();
	outConstants.m_Atlas = bbReq.m_Atlas;
	outConstants.m_BillboardInfoFlags = (u32)bbReq.m_Mode + 1u;
	if (bbReq.m_Flags.m_FlipU && bbReq.m_Flags.m_FlipV)
		outConstants.m_BillboardInfoFlags |= 8u;
	if (bbReq.m_Flags.m_HasAtlasBlending)
		outConstants.m_BillboardInfoFlags |= 16u;
	if (bbReq.m_Flags.m_FlipU)
		outConstants.m_BillboardInfoFlags |= 32u;
	outConstants.m_NormalBendingFactor = bbReq.m_NormalsBendingFactor;
	outConstants.m_HasBillboardInfo = true;
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Billboard_GPUStorage::AllocBuffers(PopcornFX::SRenderContext &ctx)
{
	(void)ctx;
	// Real alloc made in main thread by CPKFXScene::ConfigureGPUStorageBatchesIFN
	return true;
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Billboard_GPUStorage::CanRender(PopcornFX::SRenderContext &ctx) const
{
	(void)ctx;
	return m_ManagedRendererGUID >= 0;
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Billboard_GPUStorage::MapBuffers(PopcornFX::SRenderContext &ctx)
{
	(void)ctx;
	return true;
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Billboard_GPUStorage::UnmapBuffers(PopcornFX::SRenderContext &ctx)
{
	(void)ctx;
	return true;
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Billboard_GPUStorage::LaunchCustomTasks(PopcornFX::SRenderContext &ctx)
{
	(void)ctx;
	return true;
}

//----------------------------------------------------------------------------

void	CUnityBatchDrawer_Billboard_GPUStorage::BeginFrame(PopcornFX::SRenderContext &ctx)
{
	(void)ctx;
}

//----------------------------------------------------------------------------

bool	CUnityBatchDrawer_Billboard_GPUStorage::EmitDrawCall(PopcornFX::SRenderContext &ctx, const PopcornFX::SDrawCallDesc &toEmit)
{
	(void)ctx;
	return _GPUStorageEmitDrawCall(toEmit);
}

//----------------------------------------------------------------------------

void	CUnityBatchDrawer_Billboard_GPUStorage::Destroy()
{
	_GPUStorageDestroy();
}

//----------------------------------------------------------------------------
__PK_API_END

#endif // (PK_PARTICLES_UPDATER_USE_D3D12 != 0)
