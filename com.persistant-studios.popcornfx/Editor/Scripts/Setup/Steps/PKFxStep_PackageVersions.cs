//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using System.Collections.Generic;
using PackageInfo = UnityEditor.PackageManager.PackageInfo;

namespace PopcornFX
{
	// The RP packages share the base package serialized types: a version mismatch surfaces as
	// broken material factories rather than as a clear error.
	public class PKFxStep_PackageVersions : IPKFxSetupStep
	{
		public string Title { get { return "Package versions"; } }
		public string Description { get { return "The PopcornFX URP and HDRP packages must be the exact same version as the base package."; } }
		public int Order { get { return PKFxSetupOrder.Environment + 10; } }
		public bool CanAutoFix { get { return false; } }

		//----------------------------------------------------------------------------

		public SSetupCheck Check()
		{
			PackageInfo basePackage = PKFxPackageInstaller.BasePackage;

			if (basePackage == null)
				return SSetupCheck.Warning("The plugin is not installed as a package, versions cannot be checked.");

			List<string> mismatches = _GetMismatchedPackages(basePackage);

			if (mismatches.Count != 0)
				return SSetupCheck.Error(_Describe(basePackage, mismatches));
			return SSetupCheck.Ok(basePackage.version);
		}

		//----------------------------------------------------------------------------

		public SSetupFix Fix()
		{
			PackageInfo basePackage = PKFxPackageInstaller.BasePackage;

			if (basePackage == null)
				return SSetupFix.Failed("The plugin is not installed as a package.");

			List<string> mismatches = _GetMismatchedPackages(basePackage);

			if (mismatches.Count == 0)
				return SSetupFix.Applied();
			// One at a time: each install triggers a domain reload, and the check re-runs after.
			if (!PKFxPackageInstaller.Install(mismatches[0]))
				return SSetupFix.Failed(null);
			return SSetupFix.Applied("Re-installing " + mismatches[0] + " at " + basePackage.version + ".");
		}

		//----------------------------------------------------------------------------

		private static List<string> _GetMismatchedPackages(PackageInfo basePackage)
		{
			List<string>	mismatches = new List<string>();
			string[]		packageNames = { PKFxPackageInstaller.kURPPackage, PKFxPackageInstaller.kHDRPPackage };

			foreach (string packageName in packageNames)
			{
				PackageInfo package = PKFxPackageInstaller.GetPackage(packageName);

				if (package != null && package.version != basePackage.version)
					mismatches.Add(packageName);
			}
			return mismatches;
		}

		//----------------------------------------------------------------------------

		private static string _Describe(PackageInfo basePackage, List<string> mismatches)
		{
			string description = "";

			foreach (string packageName in mismatches)
			{
				PackageInfo package = PKFxPackageInstaller.GetPackage(packageName);

				description += (description.Length != 0 ? ", " : "") + packageName + " is " + (package != null ? package.version : "missing");
			}
			return description + " (base package is " + basePackage.version + ").";
		}
	}
}
