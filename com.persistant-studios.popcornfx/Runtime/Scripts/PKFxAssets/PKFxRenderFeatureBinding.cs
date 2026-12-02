//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using System;
using System.Collections;
using System.Collections.Generic;
using UnityEngine;
using UnityEngine.Serialization;

namespace PopcornFX
{
	public class PKFxRenderFeatureBinding : PKFxShaderInputBindings
	{
		public bool						m_UseShader = true;
#if UNITY_EDITOR
		public Shader					m_Shader = null;
		public Material					m_Material = null;
#endif

		public bool[]					m_RenderTypes;
		public bool[]					m_BlendMode;
        public bool						m_IsLegacy;
		[FormerlySerializedAs("m_ShaderMask")]
		public EShaderVariationFlags	m_SupportedShaderMask = 0;
		public EShaderVariationFlags	m_MandatoryShaderMask = 0;
		public EBillboardLocation		m_BillboardingLocation = EBillboardLocation.CPU;
		public EParticleStorage			m_StorageLocation = EParticleStorage.CPU;

		public PKFxRenderFeatureBinding()
		{
			m_BlendMode = new bool[(int)EBlendMode.UniformFlags_Count];
			m_RenderTypes = new bool[(int)ERendererType.RendererType_Count];
			m_IsLegacy = false;
		}

		public void Awake()
		{
			if (m_BlendMode.Length < (int)EBlendMode.UniformFlags_Count)
			{
				bool[] upgrade = new bool[(int)EBlendMode.UniformFlags_Count];
				for (uint i = 0; i < m_BlendMode.Length; ++i)
				{
					upgrade[i] = m_BlendMode[i];
				}
				m_BlendMode = upgrade;
			}
			if (m_RenderTypes.Length < (int)ERendererType.RendererType_Count)
			{
				bool[] upgrade = new bool[(int)ERendererType.RendererType_Count];
				for (uint i = 0; i < m_RenderTypes.Length; ++i)
				{
					upgrade[i] = m_RenderTypes[i];
				}
				m_RenderTypes = upgrade;
			}
		}

		public void OnEnable()
		{
		}

		public bool IsMatchingRendererDesc(SBatchDesc desc)
		{
			if (desc.m_IsLegacy != m_IsLegacy)
				return false;

			if (!m_RenderTypes[(int)desc.m_Type])
				return false;
			if (desc.m_Type == ERendererType.Billboard || desc.m_Type == ERendererType.Mesh)
			{
				if (desc.m_GPUStorage != (m_StorageLocation == EParticleStorage.GPU))
					return false;
			}
			if (desc.m_Type == ERendererType.Billboard)
			{
				if (!desc.m_GPUStorage &&
					(PKFxSettings.UseGPUBillboarding && m_BillboardingLocation == EBillboardLocation.CPU ||
					!PKFxSettings.UseGPUBillboarding && m_BillboardingLocation == EBillboardLocation.GPU))
					return false;
			}
			if (!m_BlendMode[(int)desc.m_BlendMode])
				return false;

			int supportedShaderMask = (int)m_SupportedShaderMask;
			int mandatoryShaderMask = (int)m_MandatoryShaderMask;

			if ((supportedShaderMask & desc.m_ShaderVariationFlags) != desc.m_ShaderVariationFlags)
				return false;
			if ((mandatoryShaderMask & desc.m_ShaderVariationFlags) != mandatoryShaderMask)
				return false;

			return true;
		}

		public bool IsMatchingRendererDesc(SMeshDesc desc)
		{
			return false;
		}
	}
}
