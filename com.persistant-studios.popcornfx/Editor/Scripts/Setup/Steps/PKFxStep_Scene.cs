//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using System.Collections.Generic;
using UnityEditor;
using UnityEngine;

namespace PopcornFX
{
	// Scene state rather than project state, so it is only reported when the open scenes
	// actually spawn effects. Inactive objects are ignored, matching what runs at play time.
	public class PKFxStep_Scene : IPKFxSetupStep, IPKFxSetupOptionalFix
	{
		public const string	kRenderingManagerName = "PKFxRenderingManager";

		public string Title { get { return "Current scene"; } }
		public string Description { get { return "A scene that spawns effects needs one " + kRenderingManagerName + " and at least one camera carrying a PKFxCamera component, otherwise nothing renders."; } }
		public int Order { get { return PKFxSetupOrder.Content + 10; } }
		public bool CanAutoFix { get { return false; } }
		public string OptionalFixLabel { get { return "Set up"; } }

		//----------------------------------------------------------------------------

		public SSetupCheck Check()
		{
			PKFxRenderingPlugin[]	plugins = _FindActive<PKFxRenderingPlugin>();
			Camera[]				cameras = _FindActive<Camera>();
			List<string>			issues = _GetIssues(plugins, cameras);

			// A scene with no effect is not broken, it is just not prepared yet, so this stays
			// Ok and the wizard offers the fix as an action rather than as a correction.
			if (_FindActive<PKFxEmitter>().Length == 0)
			{
				if (issues.Count == 0)
					return SSetupCheck.Ok("No effect in the open scene(s), and the scene is already set up.");
				return SSetupCheck.Ok("No effect in the open scene(s) yet: " + string.Join(", ", issues.ToArray()) + ".");
			}

			if (issues.Count != 0)
				return SSetupCheck.Error(string.Join(", ", issues.ToArray()) + ".");
			return SSetupCheck.Ok(_CountCamerasWithPKFx(cameras) + " of " + cameras.Length + " camera(s) render effects.");
		}

		//----------------------------------------------------------------------------

		private static List<string> _GetIssues(PKFxRenderingPlugin[] plugins, Camera[] cameras)
		{
			List<string> issues = new List<string>();

			if (plugins.Length == 0)
				issues.Add("no " + kRenderingManagerName);
			else if (plugins.Length > 1)
				issues.Add(plugins.Length + " rendering managers, which disable each other on play");

			if (cameras.Length == 0)
				issues.Add("no camera");
			else if (_CountCamerasWithPKFx(cameras) == 0)
				issues.Add("no camera carries a PKFxCamera component");
			return issues;
		}

		//----------------------------------------------------------------------------

		public SSetupFix Fix()
		{
			PKFxRenderingPlugin[] plugins = _FindActive<PKFxRenderingPlugin>();

			// Deleting one of them is the user's call: they may have set them up differently.
			if (plugins.Length > 1)
				return SSetupFix.Failed("Delete the extra " + kRenderingManagerName + " objects first, only one can be active.");

			List<string> applied = new List<string>();

			if (plugins.Length == 0)
			{
				GameObject renderingManager = new GameObject(kRenderingManagerName);

				renderingManager.AddComponent<PKFxRenderingPlugin>();
				Undo.RegisterCreatedObjectUndo(renderingManager, "Create " + kRenderingManagerName);
				applied.Add("added a " + kRenderingManagerName);
			}

			Camera[]	cameras = _FindActive<Camera>();
			string		blocked = null;

			if (cameras.Length == 0)
				blocked = "the open scene(s) have no camera to add a PKFxCamera to";
			else if (_CountCamerasWithPKFx(cameras) == 0)
			{
				Camera target = Camera.main != null ? Camera.main : cameras[0];

				Undo.AddComponent<PKFxCamera>(target.gameObject);
				applied.Add("added a PKFxCamera to \"" + target.name + "\"");
			}

			// Reporting a failure after having already created the rendering manager would
			// throw away work that was applied, so only a fix that did nothing fails.
			if (applied.Count == 0)
				return blocked != null ? SSetupFix.Failed(blocked + ".") : SSetupFix.Applied("The open scene(s) already have everything they need.");

			string message = "Scene: " + string.Join(", ", applied.ToArray()) + ".";

			if (blocked != null)
				message += " Still missing: " + blocked + ".";
			return SSetupFix.Applied(message);
		}

		//----------------------------------------------------------------------------

		private static T[] _FindActive<T>() where T : UnityEngine.Object
		{
#if UNITY_6000_0_OR_NEWER
			return UnityEngine.Object.FindObjectsByType<T>(FindObjectsSortMode.None);
#else
			return UnityEngine.Object.FindObjectsOfType<T>();
#endif
		}

		//----------------------------------------------------------------------------

		private static int _CountCamerasWithPKFx(Camera[] cameras)
		{
			int count = 0;

			foreach (Camera camera in cameras)
			{
				if (camera.GetComponent<PKFxCamera>() != null)
					++count;
			}
			return count;
		}
	}
}
