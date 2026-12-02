//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
// Compatibility Mode API: always there before Unity 6.3, behind URP_COMPATIBILITY_MODE in 6.3, gone after.
#if !UNITY_6000_3_OR_NEWER || (URP_COMPATIBILITY_MODE && !UNITY_6000_4_OR_NEWER)
#define PKFX_URP_COMPATIBILITY_API
#endif
using System.Collections.Generic;
using UnityEngine;
using UnityEngine.Rendering;
using UnityEngine.Rendering.Universal;
#if UNITY_6000_0_OR_NEWER
using UnityEngine.Rendering.RenderGraphModule;
#endif

namespace PopcornFX
{
	// Only drawer of the PKFxDistortion pass (URP_ParticleShader_Distortion): without it, distortion particles are invisible.
	[DisallowMultipleRendererFeature("PopcornFX Distortion")]
	public class PKFxDistortionRendererFeature : ScriptableRendererFeature
	{
		public const string			kShaderPassName = "PKFxDistortion";
		public const string			kSceneColorTextureName = "_PKFxDistortionSceneColor";

		public RenderPassEvent		m_RenderPassEvent = RenderPassEvent.AfterRenderingTransparents;

		private PKFxDistortionPass	m_Pass;

		private static bool			s_Watching = false;
		private static bool			s_Enqueued = false;
		private static int			s_ContextsWithoutPass = 0;

		//----------------------------------------------------------------------------
		// Warns once when a material only this feature draws is used but the feature never runs.

		public static void WatchMaterial(Material material)
		{
			if (s_Watching || material == null || !_HasDistortionPass(material.shader))
				return;
			s_Watching = true;
			s_Enqueued = false;
			s_ContextsWithoutPass = 0;
			RenderPipelineManager.endContextRendering += _CheckPassEnqueued;
		}

		//----------------------------------------------------------------------------

		private static bool _HasDistortionPass(Shader shader)
		{
			if (shader == null)
				return false;

			ShaderTagId lightModeTag = new ShaderTagId("LightMode");

			for (int i = 0; i < shader.passCount; ++i)
			{
				if (shader.FindPassTagValue(i, lightModeTag).name == kShaderPassName)
					return true;
			}
			return false;
		}

		//----------------------------------------------------------------------------

		private static void _CheckPassEnqueued(ScriptableRenderContext context, List<Camera> cameras)
		{
			bool hasViewCamera = false;

			foreach (Camera camera in cameras)
			{
				if (camera.cameraType == CameraType.Game || camera.cameraType == CameraType.SceneView)
				{
					hasViewCamera = true;
					break;
				}
			}
			if (!hasViewCamera)
				return;
			if (!s_Enqueued && ++s_ContextsWithoutPass < 3)
				return;
			RenderPipelineManager.endContextRendering -= _CheckPassEnqueued;
			s_Watching = false;
			if (!s_Enqueued)
				Debug.LogWarning("[PopcornFX] Distortion particles are invisible: they are only drawn by the PopcornFX Distortion renderer feature, which did not run. Add it to the URP renderers with Window > PopcornFX > Setup, or turn off \"Distort transparent objects\" and reimport the effects.");
		}

		//----------------------------------------------------------------------------

		public override void Create()
		{
			m_Pass = new PKFxDistortionPass();
		}

		//----------------------------------------------------------------------------

		public override void AddRenderPasses(ScriptableRenderer renderer, ref RenderingData renderingData)
		{
			CameraType cameraType = renderingData.cameraData.cameraType;

			if (cameraType == CameraType.Preview || cameraType == CameraType.Reflection)
				return;
			if (!PKFxSettings.EnableDistortion || !PKFxSettings.URPDistortionAfterTransparents)
				return;
			m_Pass.renderPassEvent = m_RenderPassEvent;
#if UNITY_6000_0_OR_NEWER
			m_Pass.ConfigureInput(ScriptableRenderPassInput.Depth);
#else
			// Only way to force an intermediate color texture before URP 17, the back buffer cannot be sampled.
			m_Pass.ConfigureInput(ScriptableRenderPassInput.Depth | ScriptableRenderPassInput.Color);
#endif
			renderer.EnqueuePass(m_Pass);
			s_Enqueued = true;
		}

		//----------------------------------------------------------------------------

		protected override void Dispose(bool disposing)
		{
			if (m_Pass != null)
				m_Pass.Dispose();
		}

		//----------------------------------------------------------------------------

		private class PKFxDistortionPass : ScriptableRenderPass
		{
			private static readonly ShaderTagId	s_ShaderTagId = new ShaderTagId(kShaderPassName);
			private static readonly int			s_SceneColorId = Shader.PropertyToID(kSceneColorTextureName);

			public PKFxDistortionPass()
			{
				profilingSampler = new ProfilingSampler("PopcornFX Distortion");
#if UNITY_6000_0_OR_NEWER
				requiresIntermediateTexture = true;
#endif
			}

			public void Dispose()
			{
#if PKFX_URP_COMPATIBILITY_API
				if (m_SceneColor != null)
					m_SceneColor.Release();
				m_SceneColor = null;
#endif
			}

#if UNITY_6000_0_OR_NEWER
			private class CopyPassData
			{
				internal TextureHandle		m_Source;
			}

			private class DrawPassData
			{
				internal RendererListHandle	m_RendererList;
			}

			//----------------------------------------------------------------------------

			public override void RecordRenderGraph(RenderGraph renderGraph, ContextContainer frameData)
			{
				UniversalResourceData	resourceData = frameData.Get<UniversalResourceData>();
				UniversalRenderingData	renderingData = frameData.Get<UniversalRenderingData>();
				UniversalCameraData		cameraData = frameData.Get<UniversalCameraData>();
				UniversalLightData		lightData = frameData.Get<UniversalLightData>();

				// The back buffer cannot be sampled.
				if (resourceData.isActiveTargetBackBuffer)
					return;

				TextureHandle	cameraColor = resourceData.activeColorTexture;
				TextureDesc		desc = renderGraph.GetTextureDesc(cameraColor);

				desc.name = kSceneColorTextureName;
				desc.msaaSamples = MSAASamples.None;
				desc.clearBuffer = false;
				desc.filterMode = FilterMode.Bilinear;
				desc.wrapMode = TextureWrapMode.Clamp;

				TextureHandle	sceneColor = renderGraph.CreateTexture(desc);

				using (IRasterRenderGraphBuilder builder = renderGraph.AddRasterRenderPass<CopyPassData>("PopcornFX Distortion Copy Color", out CopyPassData passData, profilingSampler))
				{
					passData.m_Source = cameraColor;
					builder.UseTexture(cameraColor, AccessFlags.Read);
					builder.SetRenderAttachment(sceneColor, 0, AccessFlags.WriteAll);
					builder.SetGlobalTextureAfterPass(sceneColor, s_SceneColorId);
					builder.SetRenderFunc(static (CopyPassData data, RasterGraphContext context) =>
					{
						Blitter.BlitTexture(context.cmd, data.m_Source, new Vector4(1.0f, 1.0f, 0.0f, 0.0f), 0.0f, true);
					});
				}

				using (IRasterRenderGraphBuilder builder = renderGraph.AddRasterRenderPass<DrawPassData>("PopcornFX Distortion", out DrawPassData passData, profilingSampler))
				{
					DrawingSettings		drawingSettings = RenderingUtils.CreateDrawingSettings(s_ShaderTagId, renderingData, cameraData, lightData, SortingCriteria.CommonTransparent);
					FilteringSettings	filteringSettings = new FilteringSettings(RenderQueueRange.all);
					RendererListParams	rendererListParams = new RendererListParams(renderingData.cullResults, drawingSettings, filteringSettings);

					passData.m_RendererList = renderGraph.CreateRendererList(rendererListParams);
					builder.UseRendererList(passData.m_RendererList);
					builder.UseTexture(sceneColor, AccessFlags.Read);
					if (resourceData.cameraDepthTexture.IsValid())
						builder.UseTexture(resourceData.cameraDepthTexture, AccessFlags.Read);
					builder.SetRenderAttachment(cameraColor, 0, AccessFlags.Write);
					if (resourceData.activeDepthTexture.IsValid())
						builder.SetRenderAttachmentDepth(resourceData.activeDepthTexture, AccessFlags.Read);
					builder.AllowGlobalStateModification(true);
					builder.SetRenderFunc(static (DrawPassData data, RasterGraphContext context) =>
					{
						context.cmd.DrawRendererList(data.m_RendererList);
					});
				}
			}
#endif

#if PKFX_URP_COMPATIBILITY_API
#pragma warning disable 0618, 0672
			private RTHandle	m_SceneColor;

			//----------------------------------------------------------------------------

			public override void OnCameraSetup(CommandBuffer cmd, ref RenderingData renderingData)
			{
				RenderTextureDescriptor	desc = renderingData.cameraData.cameraTargetDescriptor;

				desc.msaaSamples = 1;
				desc.depthBufferBits = 0;
				RenderingUtils.ReAllocateIfNeeded(ref m_SceneColor, desc, FilterMode.Bilinear, TextureWrapMode.Clamp, name: kSceneColorTextureName);
			}

			//----------------------------------------------------------------------------

			public override void Execute(ScriptableRenderContext context, ref RenderingData renderingData)
			{
				CommandBuffer	cmd = CommandBufferPool.Get();
				RTHandle		cameraColor = renderingData.cameraData.renderer.cameraColorTargetHandle;
				RTHandle		cameraDepth = renderingData.cameraData.renderer.cameraDepthTargetHandle;

				using (new ProfilingScope(cmd, profilingSampler))
				{
					Blitter.BlitCameraTexture(cmd, cameraColor, m_SceneColor);
					cmd.SetGlobalTexture(s_SceneColorId, m_SceneColor);
					CoreUtils.SetRenderTarget(cmd, cameraColor, cameraDepth);
					context.ExecuteCommandBuffer(cmd);
					cmd.Clear();

					DrawingSettings		drawingSettings = CreateDrawingSettings(s_ShaderTagId, ref renderingData, SortingCriteria.CommonTransparent);
					FilteringSettings	filteringSettings = new FilteringSettings(RenderQueueRange.all);

					context.DrawRenderers(renderingData.cullResults, ref drawingSettings, ref filteringSettings);
				}
				context.ExecuteCommandBuffer(cmd);
				CommandBufferPool.Release(cmd);
			}
#pragma warning restore 0618, 0672
#endif
		}
	}
}
