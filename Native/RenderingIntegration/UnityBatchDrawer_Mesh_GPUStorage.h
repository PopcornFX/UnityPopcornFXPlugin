//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL. All Rights Reserved.
// https://www.popcornfx.com/terms-and-conditions/
//----------------------------------------------------------------------------
#pragma once

#include <pk_particles/include/Renderers/ps_renderer_base.h>
#include <pk_render_helpers/include/batch_jobs/rh_batch_jobs_mesh_gpu.h>
#include "UnityRendererCache.h"
#include "FrameCollectorUnityTypes.h"
#include "UnityGPUStorageBatch.h"

#if	(PK_PARTICLES_UPDATER_USE_D3D12 != 0)

__PK_API_BEGIN
//----------------------------------------------------------------------------

// Mesh atlases (per-particle mesh ids) and mesh LODs are not implem yet
// Those layers are kept on the CPU updater.
class	CUnityBatchDrawer_Mesh_GPUStorage : public PopcornFX::CRendererBatchJobs_Mesh_GPUBB, public CUnityGPUStorageBatch
{
public:
	CUnityBatchDrawer_Mesh_GPUStorage();
	~CUnityBatchDrawer_Mesh_GPUStorage();

	virtual bool		Setup(const PopcornFX::CRendererDataBase *renderer,
							  const PopcornFX::CParticleRenderMedium *owner,
							  const PopcornFX::CFrameCollector *fc,
							  const PopcornFX::CStringId &storageClass) override;

	virtual bool		AreRenderersCompatible(const PopcornFX::CRendererDataBase *rendererA,
											   const PopcornFX::CRendererDataBase *rendererB) const override;

	virtual bool		AllocBuffers(PopcornFX::SRenderContext &ctx) override;
	virtual bool		CanRender(PopcornFX::SRenderContext &ctx) const override;
	virtual bool		MapBuffers(PopcornFX::SRenderContext &ctx) override;
	virtual bool		UnmapBuffers(PopcornFX::SRenderContext &ctx) override;
	virtual bool		LaunchCustomTasks(PopcornFX::SRenderContext &ctx) override;

	virtual void		BeginFrame(PopcornFX::SRenderContext &ctx) override;
	virtual bool		EmitDrawCall(PopcornFX::SRenderContext &ctx, const PopcornFX::SDrawCallDesc &toEmit) override;
	virtual void		Destroy() override;

protected:
	virtual bool		_ResolveFieldStreams(	const Drawers::SBase_DrawRequest		*dr,
												const CParticleStreamToRender_D3D12		*stream,
												SGPUStorageFieldOffsets					&outFields) const override;

private:
	bool				_FillCacheMeshCounts(CUnityRendererCache &cache, u32 &outTotalMeshCount);
};

//----------------------------------------------------------------------------
__PK_API_END

#endif // (PK_PARTICLES_UPDATER_USE_D3D12 != 0)
