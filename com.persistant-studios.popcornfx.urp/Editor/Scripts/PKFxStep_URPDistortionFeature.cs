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
	public class PKFxStep_URPDistortionFeature : IPKFxSetupStep
	{
		public string Title { get { return "URP distortion renderer feature"; } }
		public string Description { get { return "When distortion is drawn after the transparent objects, only the PopcornFX distortion renderer feature draws the distortion particles. Without it on a URP renderer, they are invisible with no error."; } }
		public int Order { get { return PKFxSetupOrder.Rendering + 31; } }
		public bool CanAutoFix { get { return true; } }

		//----------------------------------------------------------------------------

		public SSetupCheck Check()
		{
			if (PKFxSettings.CheckRenderPipeline() != PKFxSettings.ERenderPipeline.URP)
				return SSetupCheck.Ok();
			if (!PKFxSettings.EnableDistortion || !PKFxSettings.URPDistortionAfterTransparents)
				return SSetupCheck.Ok("Distortion is not drawn after the transparent objects.");

			List<ScriptableRendererData> renderers = _GetRendererDatas();

			if (renderers.Count == 0)
				return SSetupCheck.Warning("No URP renderer found in the graphics or quality settings.");

			List<string> missing = new List<string>();

			foreach (ScriptableRendererData renderer in renderers)
			{
				if (!_HasFeature(renderer))
					missing.Add("\"" + renderer.name + "\"");
			}
			if (missing.Count != 0)
				return SSetupCheck.Error("The distortion renderer feature is missing on " + string.Join(", ", missing.ToArray()) + ".");
			return SSetupCheck.Ok(renderers.Count + " URP renderer(s) configured.");
		}

		//----------------------------------------------------------------------------

		public SSetupFix Fix()
		{
			List<ScriptableRendererData> renderers = _GetRendererDatas();
			List<string> skipped = new List<string>();
			int changed = 0;

			if (renderers.Count == 0)
				return SSetupFix.Failed("No URP renderer found in the graphics or quality settings.");

			foreach (ScriptableRendererData renderer in renderers)
			{
				if (_HasFeature(renderer))
					continue;
				if (!EditorUtility.IsPersistent(renderer))
				{
					skipped.Add("\"" + renderer.name + "\"");
					continue;
				}
				_AddFeature(renderer);
				++changed;
			}
			if (changed != 0)
				AssetDatabase.SaveAssets();
			if (skipped.Count != 0)
				return SSetupFix.Failed("Add the PopcornFX Distortion renderer feature by hand to " + string.Join(", ", skipped.ToArray()) + ", these renderers are not saved assets.");
			if (changed == 0)
				return SSetupFix.Applied();
			return SSetupFix.Applied("Added the distortion renderer feature to " + changed + " URP renderer(s).");
		}

		//----------------------------------------------------------------------------

		private static bool _HasFeature(ScriptableRendererData renderer)
		{
			foreach (ScriptableRendererFeature feature in renderer.rendererFeatures)
			{
				if (feature is PKFxDistortionRendererFeature)
					return true;
			}
			return false;
		}

		//----------------------------------------------------------------------------
		// Mirrors ScriptableRendererDataEditor.AddComponent: m_RendererFeatureMap must match m_RendererFeatures index for index.

		private static void _AddFeature(ScriptableRendererData renderer)
		{
			PKFxDistortionRendererFeature feature = ScriptableObject.CreateInstance<PKFxDistortionRendererFeature>();

			feature.name = "PopcornFX Distortion";
			feature.hideFlags |= HideFlags.HideInHierarchy;
			AssetDatabase.AddObjectToAsset(feature, renderer);

			SerializedObject	serializedRenderer = new SerializedObject(renderer);
			SerializedProperty	features = serializedRenderer.FindProperty("m_RendererFeatures");
			SerializedProperty	featureMap = serializedRenderer.FindProperty("m_RendererFeatureMap");

			features.arraySize++;
			features.GetArrayElementAtIndex(features.arraySize - 1).objectReferenceValue = feature;
			featureMap.arraySize = features.arraySize;
			for (int i = 0; i < features.arraySize; ++i)
			{
				Object	existing = features.GetArrayElementAtIndex(i).objectReferenceValue;
				long	localId = 0;

				if (existing != null)
					AssetDatabase.TryGetGUIDAndLocalFileIdentifier(existing, out string guid, out localId);
				featureMap.GetArrayElementAtIndex(i).longValue = localId;
			}
			serializedRenderer.ApplyModifiedProperties();
			renderer.SetDirty();
			EditorUtility.SetDirty(renderer);
		}

		//----------------------------------------------------------------------------

		private static List<ScriptableRendererData> _GetRendererDatas()
		{
			List<ScriptableRendererData> renderers = new List<ScriptableRendererData>();
			List<UniversalRenderPipelineAsset> assets = new List<UniversalRenderPipelineAsset>();

			_AddIFN(assets, GraphicsSettings.defaultRenderPipeline as UniversalRenderPipelineAsset);
			for (int i = 0; i < QualitySettings.names.Length; ++i)
				_AddIFN(assets, QualitySettings.GetRenderPipelineAssetAt(i) as UniversalRenderPipelineAsset);

			foreach (UniversalRenderPipelineAsset asset in assets)
			{
				SerializedProperty list = new SerializedObject(asset).FindProperty("m_RendererDataList");

				if (list == null)
					continue;
				for (int i = 0; i < list.arraySize; ++i)
				{
					ScriptableRendererData renderer = list.GetArrayElementAtIndex(i).objectReferenceValue as ScriptableRendererData;

					if (renderer != null && !renderers.Contains(renderer))
						renderers.Add(renderer);
				}
			}
			return renderers;
		}

		//----------------------------------------------------------------------------

		private static void _AddIFN(List<UniversalRenderPipelineAsset> assets, UniversalRenderPipelineAsset asset)
		{
			if (asset != null && !assets.Contains(asset))
				assets.Add(asset);
		}
	}
}
