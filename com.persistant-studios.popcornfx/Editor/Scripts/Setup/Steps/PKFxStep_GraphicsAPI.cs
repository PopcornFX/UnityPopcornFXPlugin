//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using System.Collections.Generic;
using UnityEditor;
using UnityEngine.Rendering;

namespace PopcornFX
{
	public class PKFxStep_GraphicsAPI : IPKFxSetupStep
	{
		public string Title { get { return "Graphics API"; } }
		public string Description { get { return "GPU simulation runs on compute: Direct3D12 on Windows, Vulkan on Android, Metal on Apple platforms. On any other API the effects silently fall back to CPU simulation."; } }
		public int Order { get { return PKFxSetupOrder.Project + 10; } }
		public bool CanAutoFix { get { return false; } }

		//----------------------------------------------------------------------------

		public SSetupCheck Check()
		{
			if (!PKFxSettings.EnableGPUSimulation)
				return SSetupCheck.Ok("GPU simulation is disabled.");

			BuildTarget			target = EditorUserBuildSettings.activeBuildTarget;
			GraphicsDeviceType	required;

			if (!_TryGetRequiredAPI(target, out required))
				return SSetupCheck.Ok();

			// Resolves the automatic list too, which on Apple platforms already is Metal.
			GraphicsDeviceType[] apis = PlayerSettings.GetGraphicsAPIs(target);

			if (apis.Length == 0 || apis[0] != required)
				return SSetupCheck.Error(target + " does not render with " + required + " first, GPU simulation will fall back to CPU.");
			return SSetupCheck.Ok(required.ToString());
		}

		//----------------------------------------------------------------------------

		public SSetupFix Fix()
		{
			BuildTarget			target = EditorUserBuildSettings.activeBuildTarget;
			GraphicsDeviceType	required;

			if (!PKFxSettings.EnableGPUSimulation || !_TryGetRequiredAPI(target, out required))
				return SSetupFix.Applied();
			if (!EditorUtility.DisplayDialog("PopcornFX Setup",
					"Make " + required + " the first graphics API for " + target + "?\n\nThis changes how the whole project renders, not only PopcornFX.",
					"Use " + required, "Cancel"))
				return SSetupFix.Failed(null);

			List<GraphicsDeviceType> apis = new List<GraphicsDeviceType>(PlayerSettings.GetGraphicsAPIs(target));

			apis.Remove(required);
			apis.Insert(0, required);
			PlayerSettings.SetUseDefaultGraphicsAPIs(target, false);
			PlayerSettings.SetGraphicsAPIs(target, apis.ToArray());
			return SSetupFix.AppliedNeedsRestart("Set " + required + " as the first graphics API for " + target + ".");
		}

		//----------------------------------------------------------------------------

		private static bool _TryGetRequiredAPI(BuildTarget target, out GraphicsDeviceType api)
		{
			api = GraphicsDeviceType.Null;

			if (target == BuildTarget.StandaloneWindows || target == BuildTarget.StandaloneWindows64)
				api = GraphicsDeviceType.Direct3D12;
			else if (target == BuildTarget.Android)
				api = GraphicsDeviceType.Vulkan;
			else if (target == BuildTarget.iOS || target == BuildTarget.StandaloneOSX)
				api = GraphicsDeviceType.Metal;
			else
				return false;
			return true;
		}
	}
}
