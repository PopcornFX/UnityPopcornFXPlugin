//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using System.Collections.Generic;
using UnityEditor;
using UnityEngine;
using UnityEngine.Rendering;
using UnityEngine.Rendering.Universal;

namespace PopcornFX
{
	// Both textures are off by default on a fresh URP asset, and a quality level can override
	// the asset, so every one of them has to be checked.
	public class PKFxStep_URPAssetFlags : IPKFxSetupStep
	{
		public string Title { get { return "URP depth and opaque textures"; } }
		public string Description { get { return "Soft particles read the camera depth texture and distortion reads the camera opaque texture. Without them those features render wrong with no error."; } }
		public int Order { get { return PKFxSetupOrder.Rendering + 30; } }
		public bool CanAutoFix { get { return true; } }

		//----------------------------------------------------------------------------

		public SSetupCheck Check()
		{
			if (PKFxSettings.CheckRenderPipeline() != PKFxSettings.ERenderPipeline.URP)
				return SSetupCheck.Ok();

			bool needsDepth = PKFxSettings.EnableSoftParticles;
			bool needsOpaque = PKFxSettings.EnableDistortion && !PKFxSettings.URPDistortionAfterTransparents;

			if (!needsDepth && !needsOpaque)
				return SSetupCheck.Ok("Neither soft particles nor distortion is enabled.");

			List<UniversalRenderPipelineAsset> assets = _GetPipelineAssets();

			if (assets.Count == 0)
				return SSetupCheck.Warning("No URP asset found in the graphics or quality settings.");

			List<string> issues = new List<string>();

			foreach (UniversalRenderPipelineAsset asset in assets)
			{
				if (needsDepth && !asset.supportsCameraDepthTexture)
					issues.Add("\"" + asset.name + "\" has no depth texture");
				if (needsOpaque && !asset.supportsCameraOpaqueTexture)
					issues.Add("\"" + asset.name + "\" has no opaque texture");
			}
			if (issues.Count != 0)
				return SSetupCheck.Error(string.Join(", ", issues.ToArray()) + ".");
			return SSetupCheck.Ok(assets.Count + " URP asset(s) configured.");
		}

		//----------------------------------------------------------------------------

		public SSetupFix Fix()
		{
			bool	needsDepth = PKFxSettings.EnableSoftParticles;
			bool	needsOpaque = PKFxSettings.EnableDistortion && !PKFxSettings.URPDistortionAfterTransparents;
			int		changed = 0;

			List<UniversalRenderPipelineAsset> assets = _GetPipelineAssets();

			if (assets.Count == 0)
				return SSetupFix.Failed("No URP asset found in the graphics or quality settings.");

			foreach (UniversalRenderPipelineAsset asset in assets)
			{
				bool dirty = false;

				if (needsDepth && !asset.supportsCameraDepthTexture)
				{
					asset.supportsCameraDepthTexture = true;
					dirty = true;
				}
				if (needsOpaque && !asset.supportsCameraOpaqueTexture)
				{
					asset.supportsCameraOpaqueTexture = true;
					dirty = true;
				}
				if (dirty)
				{
					EditorUtility.SetDirty(asset);
					++changed;
				}
			}
			if (changed == 0)
				return SSetupFix.Applied();
			AssetDatabase.SaveAssets();
			return SSetupFix.Applied("Enabled the required camera textures on " + changed + " URP asset(s).");
		}

		//----------------------------------------------------------------------------

		private static List<UniversalRenderPipelineAsset> _GetPipelineAssets()
		{
			List<UniversalRenderPipelineAsset> assets = new List<UniversalRenderPipelineAsset>();

			_AddIFN(assets, GraphicsSettings.defaultRenderPipeline as UniversalRenderPipelineAsset);
			for (int i = 0; i < QualitySettings.names.Length; ++i)
				_AddIFN(assets, QualitySettings.GetRenderPipelineAssetAt(i) as UniversalRenderPipelineAsset);
			return assets;
		}

		//----------------------------------------------------------------------------

		private static void _AddIFN(List<UniversalRenderPipelineAsset> assets, UniversalRenderPipelineAsset asset)
		{
			if (asset != null && !assets.Contains(asset))
				assets.Add(asset);
		}
	}
}
