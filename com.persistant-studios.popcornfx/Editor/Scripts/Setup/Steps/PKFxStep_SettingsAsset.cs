//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using System.Collections.Generic;
using System.IO;
using UnityEditor;
using UnityEngine;

namespace PopcornFX
{
	// Runtime loads it through Resources.Load, so it has to be named PKFxSettings, live in a
	// Resources folder, and be unique.
	public class PKFxStep_SettingsAsset : IPKFxSetupStep
	{
		public const string	kDefaultFolder = "Assets/Resources";

		public string Title { get { return "PopcornFX settings asset"; } }
		public string Description { get { return "A single " + PKFxSettings.kSettingsAssetName + " asset, in a Resources folder, holds the plugin configuration."; } }
		public int Order { get { return PKFxSetupOrder.Assets; } }
		public bool CanAutoFix { get { return true; } }

		//----------------------------------------------------------------------------

		public SSetupCheck Check()
		{
			List<string> paths = FindSettingsAssets();

			if (paths.Count == 0)
				return SSetupCheck.Error("No " + PKFxSettings.kSettingsAssetName + " asset in the project.");
			if (paths.Count > 1)
				return SSetupCheck.NeedsUser("Found " + paths.Count + " settings assets, only one can be used:\n" + string.Join("\n", paths.ToArray()));
			if (!IsLoadableFromResources(paths[0]))
				return SSetupCheck.Error("\"" + paths[0] + "\" is not loadable at runtime, it must be named " + PKFxSettings.kSettingsAssetName + " and sit inside a Resources folder.");
			return SSetupCheck.Ok(paths[0]);
		}

		//----------------------------------------------------------------------------

		public SSetupFix Fix()
		{
			List<string> paths = FindSettingsAssets();

			if (paths.Count > 1)
				return SSetupFix.Failed("Delete the duplicate settings assets first, only one can be kept.");

			if (paths.Count == 0)
			{
				if (!PKFxEditorFolderUtils.EnsureFolder(kDefaultFolder))
					return SSetupFix.Failed("Could not create \"" + kDefaultFolder + "\".");

				string			path = kDefaultFolder + "/" + PKFxSettings.kSettingsAssetName + PKFxSettings.kSettingsAssetExtension;
				PKFxSettings	settings = ScriptableObject.CreateInstance<PKFxSettings>();

				AssetDatabase.CreateAsset(settings, path);
				PKFxSettings.SetInstance(settings);
				PKFxSettings.URPDistortionAfterTransparents = true;
				EditorUtility.SetDirty(settings);
				AssetDatabase.SaveAssets();
				return SSetupFix.Applied("Created \"" + path + "\".");
			}

			if (IsLoadableFromResources(paths[0]))
				return SSetupFix.Applied();

			if (!PKFxEditorFolderUtils.EnsureFolder(kDefaultFolder))
				return SSetupFix.Failed("Could not create \"" + kDefaultFolder + "\".");

			string	destination = kDefaultFolder + "/" + PKFxSettings.kSettingsAssetName + PKFxSettings.kSettingsAssetExtension;
			string	error = AssetDatabase.MoveAsset(paths[0], destination);

			if (!string.IsNullOrEmpty(error))
				return SSetupFix.Failed("Could not move \"" + paths[0] + "\" to \"" + destination + "\": " + error);
			AssetDatabase.SaveAssets();
			PKFxSettings.SetInstance(null);
			return SSetupFix.Applied("Moved the settings asset to \"" + destination + "\".");
		}

		//----------------------------------------------------------------------------

		public static List<string> FindSettingsAssets()
		{
			string[]		guids = AssetDatabase.FindAssets("t:PKFxSettings");
			List<string>	paths = new List<string>();

			foreach (string guid in guids)
				paths.Add(AssetDatabase.GUIDToAssetPath(guid));
			paths.Sort();
			return paths;
		}

		//----------------------------------------------------------------------------

		public static bool IsLoadableFromResources(string assetPath)
		{
			if (Path.GetFileNameWithoutExtension(assetPath) != PKFxSettings.kSettingsAssetName)
				return false;
			return assetPath.Replace('\\', '/').Contains("/Resources/");
		}
	}
}
