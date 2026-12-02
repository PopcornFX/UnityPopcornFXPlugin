//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using UnityEditor;

namespace PopcornFX
{
	public class PKFxStep_UnsafeCode : IPKFxSetupStep
	{
		public string Title { get { return "Allow unsafe code"; } }
		public string Description { get { return "The plugin passes particle buffers to the native runtime through unsafe pointers, which requires \"Allow unsafe code\" in the player settings."; } }
		public int Order { get { return PKFxSetupOrder.Project; } }
		public bool CanAutoFix { get { return true; } }

		//----------------------------------------------------------------------------

		public SSetupCheck Check()
		{
			if (!PlayerSettings.allowUnsafeCode)
				return SSetupCheck.Error("\"Allow unsafe code\" is disabled in the player settings.");
			return SSetupCheck.Ok();
		}

		//----------------------------------------------------------------------------

		public SSetupFix Fix()
		{
			PlayerSettings.allowUnsafeCode = true;
			return SSetupFix.Applied("Enabled \"Allow unsafe code\" in the player settings.");
		}
	}
}
