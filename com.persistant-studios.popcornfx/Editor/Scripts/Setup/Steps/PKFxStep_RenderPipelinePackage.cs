//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using PackageInfo = UnityEditor.PackageManager.PackageInfo;

namespace PopcornFX
{
	public class PKFxStep_RenderPipelinePackage : IPKFxSetupStep
	{
		public string Title { get { return "Render pipeline package"; } }
		public string Description { get { return "URP and HDRP projects need the matching PopcornFX package, which carries the shaders and the material factory for that pipeline."; } }
		public int Order { get { return PKFxSetupOrder.Environment + 5; } }
		public bool CanAutoFix { get { return false; } }

		//----------------------------------------------------------------------------

		public SSetupCheck Check()
		{
			PKFxSettings.ERenderPipeline	pipeline = PKFxSettings.CheckRenderPipeline();
			string							required = PKFxPackageInstaller.GetRequiredPackage(pipeline);

			if (required == null)
				return SSetupCheck.Ok("Legacy render pipeline, no extra package needed.");

			PackageInfo package = PKFxPackageInstaller.GetPackage(required);

			if (package == null)
				return SSetupCheck.NeedsUser("The project renders with " + pipeline + " but " + required + " is not installed.");
			return SSetupCheck.Ok(required + "@" + package.version);
		}

		//----------------------------------------------------------------------------

		public SSetupFix Fix()
		{
			string required = PKFxPackageInstaller.GetRequiredPackage(PKFxSettings.CheckRenderPipeline());

			if (required == null)
				return SSetupFix.Applied();
			if (!PKFxPackageInstaller.Install(required))
				return SSetupFix.Failed(null);
			return SSetupFix.Applied("Installing " + required + ", the package manager will finish shortly.");
		}
	}
}
