//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using UnityEngine;

namespace PopcornFX
{
	public class PKFxStep_UnityVersion : IPKFxSetupStep
	{
		public const int	kMinMajor = 2022;
		public const int	kMinMinor = 3;

		public string Title { get { return "Unity version"; } }
		public string Description { get { return "PopcornFX requires Unity " + kMinMajor + "." + kMinMinor + " or newer."; } }
		public int Order { get { return PKFxSetupOrder.Environment; } }
		public bool CanAutoFix { get { return false; } }

		//----------------------------------------------------------------------------

		public SSetupCheck Check()
		{
			int major;
			int minor;

			if (!_ParseVersion(Application.unityVersion, out major, out minor))
				return SSetupCheck.Warning("Could not parse the editor version \"" + Application.unityVersion + "\".");
			if (major < kMinMajor || (major == kMinMajor && minor < kMinMinor))
				return SSetupCheck.Error("Unity " + Application.unityVersion + " is older than the minimum supported version " + kMinMajor + "." + kMinMinor + ".");
			return SSetupCheck.Ok(Application.unityVersion);
		}

		//----------------------------------------------------------------------------

		public SSetupFix Fix()
		{
			return SSetupFix.Failed("Open the project with Unity " + kMinMajor + "." + kMinMinor + " or newer.");
		}

		//----------------------------------------------------------------------------

		private static bool _ParseVersion(string version, out int major, out int minor)
		{
			major = 0;
			minor = 0;

			string[] parts = version.Split('.');

			if (parts.Length < 2)
				return false;
			return int.TryParse(parts[0], out major) && int.TryParse(parts[1], out minor);
		}
	}
}
