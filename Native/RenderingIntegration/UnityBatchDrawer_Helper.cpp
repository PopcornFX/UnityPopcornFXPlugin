//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL. All Rights Reserved.
// https://www.popcornfx.com/terms-and-conditions/
//----------------------------------------------------------------------------

#include "precompiled.h"
#include "UnityBatchDrawer_Helper.h"
#include "FrameCollectorUnityTypes.h"
#include <pk_render_helpers/include/render_features/rh_features_basic.h>
#include <RuntimeManager.h>


//----------------------------------------------------------------------------

u32		SParticleSourceBuffers::MissingSourceFlags(u32 shaderVariationFlags, bool isEmissive3) const
{
	const bool	hasCorrectDeformation = (shaderVariationFlags & ShaderVariationFlags::Has_CorrectDeformation) != 0;
	const bool	hasAnimBlend = (shaderVariationFlags & ShaderVariationFlags::Has_AnimBlend) != 0;
	u32			missing = 0;

	if ((shaderVariationFlags & ShaderVariationFlags::Has_Lighting) != 0 && m_Normals == null)
		missing |= ShaderVariationFlags::Has_Lighting;
	if ((shaderVariationFlags & ShaderVariationFlags::Has_Color) != 0 && m_Colors == null)
		missing |= ShaderVariationFlags::Has_Color;
	if (hasCorrectDeformation && (m_UVFactors == null || m_UVRemap == null))
		missing |= ShaderVariationFlags::Has_CorrectDeformation;
	if (hasAnimBlend && (m_TexCoords0 == null || m_TexCoords1 == null || m_AtlasId == null))
		missing |= ShaderVariationFlags::Has_AnimBlend;
	if ((shaderVariationFlags & ShaderVariationFlags::Has_AlphaRemap) != 0 && m_AlphaCursor == null)
		missing |= ShaderVariationFlags::Has_AlphaRemap;
	if ((shaderVariationFlags & ShaderVariationFlags::Has_Emissive) != 0 &&
		(isEmissive3 ? m_EmissiveColors3 == null : m_EmissiveColors4 == null))
		missing |= ShaderVariationFlags::Has_Emissive;
	// The rotation is packed with another semantic in the corrected and anim-blended layouts, but
	// _CopyData fills it in all three, so it is always required.
	if ((shaderVariationFlags & ShaderVariationFlags::Has_TransformUVs) != 0 &&
		(m_TransformUVsScale == null || m_TransformUVsOffset == null || m_TransformUVsRotate == null))
		missing |= ShaderVariationFlags::Has_TransformUVs;
	if ((shaderVariationFlags & ShaderVariationFlags::Has_Atlas) != 0 && m_AtlasId == null)
		missing |= ShaderVariationFlags::Has_Atlas;
	if ((shaderVariationFlags & ShaderVariationFlags::Has_AlphaMasks) != 0 &&
		(m_AlphaMasksCursor1 == null || m_AlphaMasksCursor2 == null))
		missing |= ShaderVariationFlags::Has_AlphaMasks;
	if ((shaderVariationFlags & ShaderVariationFlags::Has_UVDistortions) != 0 &&
		(m_UVDistortionsCursor1 == null || m_UVDistortionsCursor2 == null))
		missing |= ShaderVariationFlags::Has_UVDistortions;
	if ((shaderVariationFlags & ShaderVariationFlags::Has_Dissolve) != 0 && m_DissolveCursor == null)
		missing |= ShaderVariationFlags::Has_Dissolve;
	return missing;
}

//----------------------------------------------------------------------------

static const char	*_ShaderVariationName(u32 flag)
{
	switch (flag)
	{
	case	ShaderVariationFlags::Has_CorrectDeformation:	return "CorrectDeformation";
	case	ShaderVariationFlags::Has_AnimBlend:			return "AnimBlend";
	case	ShaderVariationFlags::Has_AlphaRemap:			return "AlphaRemap";
	case	ShaderVariationFlags::Has_Lighting:				return "Lighting";
	case	ShaderVariationFlags::Has_Color:				return "Color";
	case	ShaderVariationFlags::Has_Atlas:				return "Atlas";
	case	ShaderVariationFlags::Has_Emissive:				return "Emissive";
	case	ShaderVariationFlags::Has_TransformUVs:			return "TransformUVs";
	case	ShaderVariationFlags::Has_AlphaMasks:			return "AlphaMasks";
	case	ShaderVariationFlags::Has_UVDistortions:		return "UVDistortions";
	case	ShaderVariationFlags::Has_Dissolve:				return "Dissolve";
	default:										return "?";
	}
}

//----------------------------------------------------------------------------

static const u32	kLayoutSelectingVariations =	ShaderVariationFlags::Has_CorrectDeformation |
													ShaderVariationFlags::Has_AnimBlend;

void	DropShaderVariationsWithoutSource(CBillboard_Exec_SOA_OAS &exec, u32 &reportedFlags)
{
	const u32	missing = exec.m_ParticleBuffers.MissingSourceFlags(exec.m_ShaderVariationFlags, exec.m_IsEmissive3);

	if (missing == 0)
		return;

	exec.m_ShaderVariationFlags &= ~(missing & ~kLayoutSelectingVariations);

	const u32	unreported = missing & ~reportedFlags;

	reportedFlags |= missing;
	for (u32 bit = 0; bit < ShaderVariationFlags::ShaderVariation_Count; ++bit)
	{
		const u32	flag = 1U << bit;

		if ((unreported & flag) != 0)
			CLog::Log(PK_WARN, "Renderer declares the '%s' shader variation but no particle stream feeds it: "
					  "the vertex attribute is left unwritten. The renderer's material and its per-particle inputs disagree.",
					  _ShaderVariationName(flag));
	}
}

//----------------------------------------------------------------------------

void	CBillboard_Exec_SOA_OAS::operator()(const Drawers::SBillboard_ExecPage &batch)
{
	const u32		renderedParticleCount = batch.m_Page->RenderedParticleCount();
	const u32		vertexCount = renderedParticleCount * batch.m_Billboarder->BillboardVertexCount();

	_CopyData(batch.m_VertexOffset, vertexCount);
}

//----------------------------------------------------------------------------

void	CBillboard_Exec_SOA_OAS::operator()(const Drawers::SRibbon_ExecBatch &batch)
{
	_CopyData(batch.FullVertexOffset(), batch.m_VertexCount);
}

//----------------------------------------------------------------------------

void	CBillboard_Exec_SOA_OAS::operator()(const Drawers::STriangle_ExecPage & batch)
{
	const u32		renderedParticleCount = batch.m_Page->RenderedParticleCount();
	const u32		vertexCount = renderedParticleCount * 3;

	_CopyData(batch.m_VertexOffset, vertexCount);
}

//----------------------------------------------------------------------------

void	CBillboard_Exec_SOA_OAS::_CopyData(u32 vertexOffset, u32 vertexCount)
{
	PK_NAMEDSCOPEDPROFILE("CBillboard_Exec_SOA_OAS::_CopyData VB Fill");

	PK_TODO("Of stride is a multiple of 16 bytes, store aligned the position");

	volatile void		*bfPtr = Mem::AdvanceRawPointer(m_MappedVertexBuffer[m_IdxView], m_VertexStride * vertexOffset);
	const u32	endVertex = vertexOffset + vertexCount;

	for (u32 vertexID = vertexOffset; vertexID < endVertex; vertexID++)
	{
		if (m_ParticleBuffers.m_Positions != null)
			FillPositions(&(m_ParticleBuffers.m_Positions[vertexID]), bfPtr, *m_SemanticOffsets);
		if ((m_ShaderVariationFlags & ShaderVariationFlags::Has_Lighting) != 0)
		{
			FillNormals(&(m_ParticleBuffers.m_Normals[vertexID]), bfPtr, *m_SemanticOffsets);
			if (m_ParticleBuffers.m_Tangents != null)
				FillTangents(&(m_ParticleBuffers.m_Tangents[vertexID]), bfPtr, *m_SemanticOffsets);
		}
		if ((m_ShaderVariationFlags & ShaderVariationFlags::Has_Color) != 0)
		{
			FillColors(&(m_ParticleBuffers.m_Colors[vertexID]), bfPtr, *m_SemanticOffsets);
		}
		if ((m_ShaderVariationFlags & ShaderVariationFlags::Has_CorrectDeformation) != 0)
		{
			if (m_ParticleBuffers.m_UVFactors != null)
				FillUVFactors(&(m_ParticleBuffers.m_UVFactors[vertexID]), bfPtr, *m_SemanticOffsets);
			if ((m_ShaderVariationFlags & ShaderVariationFlags::Has_AlphaRemap) != 0)
				FillAlphaCursor(&(m_ParticleBuffers.m_AlphaCursor[vertexID]), bfPtr, *m_SemanticOffsets); // Packed with UVFactor
			if ((m_ShaderVariationFlags & ShaderVariationFlags::Has_TransformUVs) != 0)
				FillTransformUVsRotate(&(m_ParticleBuffers.m_TransformUVsRotate[vertexID]), bfPtr, *m_SemanticOffsets); // Packed with UVFactor

			if (m_ParticleBuffers.m_UVRemap != null)
				FillUVScalesAndOffsets(&(((CFloat4*)m_ParticleBuffers.m_UVRemap)[vertexID]), bfPtr, *m_SemanticOffsets);
		}
		else if ((m_ShaderVariationFlags & ShaderVariationFlags::Has_AnimBlend) != 0)
		{
			if (m_ParticleBuffers.m_TexCoords0 != null)
				FillUV0(&(m_ParticleBuffers.m_TexCoords0[vertexID]), bfPtr, *m_SemanticOffsets);
			if (m_ParticleBuffers.m_TexCoords1 != null)
				FillUV1(&(m_ParticleBuffers.m_TexCoords1[vertexID]), bfPtr, *m_SemanticOffsets);
			if (m_ParticleBuffers.m_AtlasId != null)
				FillAtlasId(&(m_ParticleBuffers.m_AtlasId[vertexID]), bfPtr, *m_SemanticOffsets);
			if ((m_ShaderVariationFlags & ShaderVariationFlags::Has_AlphaRemap) != 0)
				FillAlphaCursor(&(m_ParticleBuffers.m_AlphaCursor[vertexID]), bfPtr, *m_SemanticOffsets); // Packed with AtlasID
			if ((m_ShaderVariationFlags & ShaderVariationFlags::Has_TransformUVs) != 0)
				FillTransformUVsRotate(&(m_ParticleBuffers.m_TransformUVsRotate[vertexID]), bfPtr, *m_SemanticOffsets); // Packed with AtlasID
		}
		else
		{
			if (PK_VERIFY(m_ParticleBuffers.m_TexCoords0 != null))
			{
				FillUV0(&(m_ParticleBuffers.m_TexCoords0[vertexID]), bfPtr, *m_SemanticOffsets);
				if ((m_ShaderVariationFlags & ShaderVariationFlags::Has_AlphaRemap) != 0)
					FillAlphaCursor(&(m_ParticleBuffers.m_AlphaCursor[vertexID]), bfPtr, *m_SemanticOffsets); // Packed with UV0
			}
		}

		if ((m_ShaderVariationFlags & ShaderVariationFlags::Has_Emissive) != 0)
		{
			if (m_IsEmissive3)
				FillEmissiveColors3(&(m_ParticleBuffers.m_EmissiveColors3[vertexID]), bfPtr, *m_SemanticOffsets);
			else
				FillEmissiveColors(&(m_ParticleBuffers.m_EmissiveColors4[vertexID]), bfPtr, *m_SemanticOffsets);
		}
		if ((m_ShaderVariationFlags & ShaderVariationFlags::Has_TransformUVs) != 0)
		{
			if ((m_ShaderVariationFlags & ShaderVariationFlags::Has_CorrectDeformation) == 0 &&
				(m_ShaderVariationFlags & ShaderVariationFlags::Has_AnimBlend) == 0)
			{
				FillTransformUVsRotate(&(m_ParticleBuffers.m_TransformUVsRotate[vertexID]), bfPtr, *m_SemanticOffsets);
				if ((m_ShaderVariationFlags & ShaderVariationFlags::Has_Atlas) != 0)
				{
					FillAtlasId(&(m_ParticleBuffers.m_AtlasId[vertexID]), bfPtr, *m_SemanticOffsets);
				}
			}
			FillTransformUVsScaleAndOffset(&(((CFloat2*)m_ParticleBuffers.m_TransformUVsScale)[vertexID]), &(((CFloat2*)m_ParticleBuffers.m_TransformUVsOffset)[vertexID]), bfPtr, *m_SemanticOffsets);
		}
		if ((m_ShaderVariationFlags & ShaderVariationFlags::Has_AlphaMasks))
		{
			FillAnimatedMaskedCursors(&(m_ParticleBuffers.m_AlphaMasksCursor1[vertexID]), &(m_ParticleBuffers.m_AlphaMasksCursor2[vertexID]), bfPtr, *m_SemanticOffsets);
		}

		if ((m_ShaderVariationFlags & ShaderVariationFlags::Has_UVDistortions))
		{
			FillUVDistortionsCursors(&(m_ParticleBuffers.m_UVDistortionsCursor1[vertexID]), &(m_ParticleBuffers.m_UVDistortionsCursor2[vertexID]), bfPtr, *m_SemanticOffsets);
		}
		if ((m_ShaderVariationFlags & ShaderVariationFlags::Has_Dissolve))
		{
			FillDissolveCursor(&(m_ParticleBuffers.m_DissolveCursor[vertexID]), bfPtr, *m_SemanticOffsets);
		}
		if (m_ParticleBuffers.m_RawTexCoords0 != null)
		{
			FillRawUV0(&(m_ParticleBuffers.m_RawTexCoords0[vertexID]), bfPtr, *m_SemanticOffsets);
		}
			
		bfPtr = Mem::AdvanceRawPointer(bfPtr, m_VertexStride);
	}
}

//----------------------------------------------------------------------------

void	CBilboard_Exec_BillboardInfo::operator()(const Drawers::CCopyStream_CPU &bb)
{
	_Prepare(bb.DrawRequests());
}

//----------------------------------------------------------------------------

void	CBilboard_Exec_BillboardInfo::operator()(const TStridedMemoryView<const Drawers::SBase_DrawRequest * const> &drawRequests)
{
	_Prepare(drawRequests);
}

//----------------------------------------------------------------------------

void	CBilboard_Exec_BillboardInfo::_Prepare(const TStridedMemoryView<const Drawers::SBase_DrawRequest * const> &drawRequests)
{
	PK_SCOPEDPROFILE();
	PK_ASSERT(drawRequests.Count() > 0);
	PK_ASSERT(m_GeomDrawRequests.Count() >= drawRequests.Count());
	const TStridedMemoryView<const Drawers::SBillboard_DrawRequest * const>	&drs = TStridedMemoryView<const Drawers::SBillboard_DrawRequest * const>::Reinterpret(drawRequests);

	for (u32 dri = 0; dri < drawRequests.Count(); ++dri)
	{
		const Drawers::SBillboard_DrawRequest			*dr = drs[dri];
		const Drawers::SBillboard_BillboardingRequest	&br = dr->m_BB;

		SBillboardInfo			&info = m_GeomDrawRequests[dri];

		info.m_Flags = br.m_Mode + 1;
		if (br.m_Flags.m_FlipU &&  br.m_Flags.m_FlipV)
			info.m_Flags |= 8U;
		if (br.m_Flags.m_HasAtlasBlending)
			info.m_Flags |= 16U;
		if (br.m_Flags.m_FlipU)
			info.m_Flags |= 32U;

		info.m_NormalBendingFactor = br.m_NormalsBendingFactor;
	}
}
