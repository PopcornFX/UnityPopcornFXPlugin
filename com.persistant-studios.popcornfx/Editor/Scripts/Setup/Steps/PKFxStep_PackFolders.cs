//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using UnityEditor;

namespace PopcornFX
{
	public class PKFxStep_PackFolders : IPKFxSetupStep
	{
		public const string	kMaterialsFolderName = "UnityMaterials";

		public string Title { get { return "Baked pack folders"; } }
		public string Description { get { return "Baked effects and the materials generated for them are written under the Unity pack path."; } }
		public int Order { get { return PKFxSetupOrder.Assets + 10; } }
		public bool CanAutoFix { get { return true; } }

		//----------------------------------------------------------------------------

		public SSetupCheck Check()
		{
			if (string.IsNullOrEmpty(PKFxSettings.UnityPackFxPath))
				return SSetupCheck.Error("The Unity pack path is empty.");

			string root = PKFxSettings.UnityPackFxRoot;

			if (!AssetDatabase.IsValidFolder(root))
				return SSetupCheck.Error("\"" + root + "\" does not exist.");
			if (!AssetDatabase.IsValidFolder(root + "/" + kMaterialsFolderName))
				return SSetupCheck.Error("\"" + root + "/" + kMaterialsFolderName + "\" does not exist.");
			return SSetupCheck.Ok(root);
		}

		//----------------------------------------------------------------------------

		public SSetupFix Fix()
		{
			if (string.IsNullOrEmpty(PKFxSettings.UnityPackFxPath))
				return SSetupFix.Failed("Set a Unity pack path in the PopcornFX settings first.");

			string root = PKFxSettings.UnityPackFxRoot;

			if (!PKFxEditorFolderUtils.EnsureFolder(root))
				return SSetupFix.Failed("Could not create \"" + root + "\".");
			if (!PKFxEditorFolderUtils.EnsureFolder(root + "/" + kMaterialsFolderName))
				return SSetupFix.Failed("Could not create \"" + root + "/" + kMaterialsFolderName + "\".");
			return SSetupFix.Applied("Created the pack folders under \"" + root + "\".");
		}
	}
}
