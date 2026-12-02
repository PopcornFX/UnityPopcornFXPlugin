//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using System.Collections.Generic;
using UnityEditor;
using PackageInfo = UnityEditor.PackageManager.PackageInfo;

namespace PopcornFX
{
	public class PKFxStep_ShaderVariantLimit : IPKFxSetupStep
	{
		public string Title { get { return "Shader variant limit"; } }
		public string Description { get { return "PopcornFX shader graphs produce more variants than the ShaderGraph default allows. Under the required limit they compile with variants missing and particles render wrong."; } }
		public int Order { get { return PKFxSetupOrder.Rendering + 20; } }
		public bool CanAutoFix { get { return true; } }

		//----------------------------------------------------------------------------

		public SSetupCheck Check()
		{
			if (!PKFxShadergraphSettingSetter.IsShaderGraphAvailable)
				return SSetupCheck.Ok("ShaderGraph is not installed.");

			int		limit;
			bool	isOverridden;

			if (!PKFxShadergraphSettingSetter.TryGetVariantLimit(out limit, out isOverridden))
				return SSetupCheck.Warning("Could not read the ShaderGraph settings, this ShaderGraph version may not be supported.");
			if (!isOverridden)
				return SSetupCheck.Error("ShaderGraph is using its default variant limit, PopcornFX needs " + PKFxShadergraphSettingSetter.kVariantLimit + ".");
			if (limit < PKFxShadergraphSettingSetter.kVariantLimit)
				return SSetupCheck.Error("The ShaderGraph variant limit is " + limit + ", PopcornFX needs " + PKFxShadergraphSettingSetter.kVariantLimit + ".");
			return SSetupCheck.Ok(limit.ToString());
		}

		//----------------------------------------------------------------------------

		public SSetupFix Fix()
		{
			if (!PKFxShadergraphSettingSetter.SetVariantCount())
				return SSetupFix.Failed("Could not change the ShaderGraph variant limit. Set \"Shader Variant Limit\" to " + PKFxShadergraphSettingSetter.kVariantLimit + " in Project Settings > Shader Graph.");

			// The limit is applied at import time, so the already imported graphs must be rebuilt.
			int reimported = _ReimportPluginShaderGraphs();

			return SSetupFix.Applied("Raised the ShaderGraph variant limit to " + PKFxShadergraphSettingSetter.kVariantLimit + " and reimported " + reimported + " shader graph(s).");
		}

		//----------------------------------------------------------------------------

		private static int _ReimportPluginShaderGraphs()
		{
			List<string> folders = new List<string>();

			_AddPackageFolderIFN(folders, PKFxPackageInstaller.kURPPackage);
			_AddPackageFolderIFN(folders, PKFxPackageInstaller.kHDRPPackage);
			if (folders.Count == 0)
				return 0;

			List<string>	paths = new List<string>();
			string[]		guids = AssetDatabase.FindAssets("t:Shader", folders.ToArray());

			foreach (string guid in guids)
			{
				string path = AssetDatabase.GUIDToAssetPath(guid);

				if (path.EndsWith(".shadergraph"))
					paths.Add(path);
			}
			if (paths.Count == 0)
				return 0;

			bool interactive = !UnityEditorInternal.InternalEditorUtility.inBatchMode;

			try
			{
				AssetDatabase.StartAssetEditing();
				for (int i = 0; i < paths.Count; ++i)
				{
					if (interactive)
						EditorUtility.DisplayProgressBar("PopcornFX Setup", "Reimporting " + paths[i], (float)i / paths.Count);
					AssetDatabase.ImportAsset(paths[i], ImportAssetOptions.ForceUpdate);
				}
			}
			finally
			{
				AssetDatabase.StopAssetEditing();
				if (interactive)
					EditorUtility.ClearProgressBar();
			}
			return paths.Count;
		}

		//----------------------------------------------------------------------------

		private static void _AddPackageFolderIFN(List<string> folders, string packageName)
		{
			PackageInfo package = PKFxPackageInstaller.GetPackage(packageName);

			if (package != null && !string.IsNullOrEmpty(package.assetPath))
				folders.Add(package.assetPath);
		}
	}
}
