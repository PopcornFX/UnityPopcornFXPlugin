//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
#pragma once

#include <pk_particles/include/Renderers/ps_renderer_base.h>
#include <pk_render_helpers/include/batch_jobs/rh_batch_jobs_billboard_cpu.h>
#include "UnityRendererCache.h"
#include "FrameCollectorUnityTypes.h"
#include "UnityBatchDrawer_Helper.h"

//----------------------------------------------------------------------------

class	CUnityBatchDrawer_Billboard : public PopcornFX::CRendererBatchJobs_Billboard_CPUBB
{
public:
	CUnityBatchDrawer_Billboard();
	~CUnityBatchDrawer_Billboard();

	virtual bool		Setup(const CRendererDataBase *renderer, const CParticleRenderMedium *owner, const PopcornFX::CFrameCollector *fc, const CStringId &storageClass) override;

	virtual bool		AreRenderersCompatible(const PopcornFX::CRendererDataBase *rendererA, const PopcornFX::CRendererDataBase *rendererB) const override;

	virtual bool		AllocBuffers(SRenderContext &ctx) override;
	virtual bool		CanRender(PopcornFX::SRenderContext &ctx) const override;
	virtual bool		MapBuffers(SRenderContext &ctx) override;
	virtual bool		UnmapBuffers(SRenderContext &ctx) override;
	virtual bool		LaunchCustomTasks(SRenderContext &ctx) override;

	virtual void		BeginFrame(PopcornFX::SRenderContext &ctx) override;
	virtual bool		StartRenderPass(PopcornFX::SRenderMediumDrawRequests &drs, PopcornFX::SRenderContext &ctx) override;
	virtual bool		EmitDrawCall(PopcornFX::SRenderContext &ctx, const PopcornFX::SDrawCallDesc &toEmit) override;
	virtual void		Destroy() override;

private:
	
	void				_OnRenderMediumActiveStateChanged(CParticleRenderMedium *renderMedium, bool active);
	void				_HideUnityRenderers();
	void				_ClearBuffers();
	void				_UpdateThread_SetUnityMeshBounds();
	void				_UpdateThread_ResizeUnityMesh(const PopcornFX::SUnityRenderContext &ctx);
	bool				_RenderThread_AllocPerViewGeomBuffers(const SGeneratedInputs &genInputs);
	bool				_RenderThread_AllocBillboardingBuffers(const SGeneratedInputs &genInputs);
	bool				_RenderThread_SetupBuffersBillboards(const SGeneratedInputs &toMap);
	bool				_PrepareCopySOA2AOS(u32 idx);
	void				_EndModifyBuffers(const PopcornFX::SUnityRenderContext &ctx, u32 viewCount);

private:
	TArray<SUnityMeshInfoPerView>	m_UnityMeshInfoPerViews;
	CParticleMaterialDescBillboard	m_MaterialDescBillboard;
	SUnityMeshInfo					m_UnityMeshInfo;
	CAABB							m_BBox;
	bool							m_MissingUnityMeshLogged = false;

	PCRectangleList					m_AtlasList;

	// --------------------------------------
	// Current exact vertex and index count:
	// --------------------------------------
	u32								m_VertexCount;
	u32								m_IndexCount;
	u32								m_ParticleCount;
	u32								m_PrevParticleCount;

	// Can we fill the buffer?
	bool							m_MeshIsValid;
	bool							m_IsEmissive3 = false;

	// Shader variations already reported as unfeedable, see DropShaderVariationsWithoutSource.
	u32								m_ReportedMissingSourceFlags = 0;

	// --------------------------------------
	// Billboarding buffers:
	// --------------------------------------
	// Buffers in which we are going to billboard the particles
	SParticleBuffers			m_ParticleBuffers;

	// Mapped Unity buffers:
	TArray<void*>				m_MappedVtxBuffer;
	TArray<void*>				m_MappedIdxBuffer;
	u32							m_MappedIdxFullSize = 0;
	u32							m_MappedIdxCopySize = 0;
	void						*m_MappedAtlasesBuffer;

	// --------------------------------------
	// FINAL SOA TO AOS COPY:
	// --------------------------------------
	TArray<CBillboard_Exec_SOA_OAS>		m_Exec_SAO2AOS;
	CBilboard_Exec_BillboardInfo		m_Exec_BillboardInfo;

};

//----------------------------------------------------------------------------
