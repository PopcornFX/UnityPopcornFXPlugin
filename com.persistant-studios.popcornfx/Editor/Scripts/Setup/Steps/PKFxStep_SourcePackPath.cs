//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using System;
using System.IO;
using UnityEditor;
using UnityEngine;

namespace PopcornFX
{
	// Nothing can guess where the PopcornFX project lives, so this one always needs the user.
	public class PKFxStep_SourcePackPath : IPKFxSetupStep
	{
		public string Title { get { return "Source effect pack"; } }
		public string Description { get { return "The folder holding your PopcornFX project, where its .pkproj file sits. Effects are baked from there into the Unity project."; } }
		public int Order { get { return PKFxSetupOrder.Content; } }
		public bool CanAutoFix { get { return false; } }

		//----------------------------------------------------------------------------

		public SSetupCheck Check()
		{
			string path = PKFxSettings.PopcornPackFxPath;

			if (string.IsNullOrEmpty(path))
				return SSetupCheck.NeedsUser("No source effect pack set, effects cannot be imported.");
			if (!Directory.Exists(path))
				return SSetupCheck.Error("The source effect pack \"" + path + "\" does not exist.");
			return SSetupCheck.Ok(path);
		}

		//----------------------------------------------------------------------------

		public SSetupFix Fix()
		{
			if (UnityEditorInternal.InternalEditorUtility.inBatchMode)
				return SSetupFix.Failed("The source effect pack path has to be set from the editor.");

			string current = PKFxSettings.PopcornPackFxPath;
			string start = Directory.Exists(current) ? current : "";
			string picked = EditorUtility.OpenFilePanelWithFilters("Choose your PopcornFX project", start, new string[] { "PopcornFX Project", "pkproj" });

			if (!File.Exists(picked))
				return SSetupFix.Failed(null);

			// Relative like the settings inspector stores it, so it survives being committed.
			string	folderPath = picked.Remove(picked.LastIndexOf('/'));
			Uri		fileUri = new Uri(folderPath);
			Uri		referenceUri = new Uri(Application.dataPath);
			string	relativePath = Uri.UnescapeDataString(referenceUri.MakeRelativeUri(fileUri).ToString());

			PKFxSettings.PopcornPackFxPath = relativePath;
			EditorUtility.SetDirty(PKFxSettings.Instance);
			AssetDatabase.SaveAssets();
			return SSetupFix.Applied("Source effect pack set to \"" + relativePath + "\".");
		}
	}
}
