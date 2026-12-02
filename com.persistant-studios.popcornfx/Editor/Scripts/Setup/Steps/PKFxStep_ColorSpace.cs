//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using UnityEditor;
using UnityEngine;

namespace PopcornFX
{
	public class PKFxStep_ColorSpace : IPKFxSetupStep
	{
		public string Title { get { return "Color space"; } }
		public string Description { get { return "Effects authored in the PopcornFX editor assume linear color. In gamma space their colors and blending do not match what the artist saw."; } }
		public int Order { get { return PKFxSetupOrder.Project + 20; } }
		public bool CanAutoFix { get { return false; } }

		//----------------------------------------------------------------------------

		public SSetupCheck Check()
		{
			if (PlayerSettings.colorSpace != ColorSpace.Linear)
				return SSetupCheck.Warning("The project renders in gamma color space.");
			return SSetupCheck.Ok("Linear.");
		}

		//----------------------------------------------------------------------------

		public SSetupFix Fix()
		{
			if (PlayerSettings.colorSpace == ColorSpace.Linear)
				return SSetupFix.Applied();
			if (!EditorUtility.DisplayDialog("PopcornFX Setup",
					"Switch the project to linear color space?\n\nThis affects every material and texture in the project, not only PopcornFX, and Unity will reimport all textures.",
					"Switch to linear", "Cancel"))
				return SSetupFix.Failed(null);
			PlayerSettings.colorSpace = ColorSpace.Linear;
			return SSetupFix.AppliedNeedsRestart("Switched the project to linear color space.");
		}
	}
}
