//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using System.Collections.Generic;
using UnityEditor;
using UnityEngine;

namespace PopcornFX
{
	// In ProjectSettings rather than EditorPrefs: the state belongs to the project, not the machine.
	[FilePath("ProjectSettings/PopcornFXSetup.asset", FilePathAttribute.Location.ProjectFolder)]
	public class PKFxSetupState : ScriptableSingleton<PKFxSetupState>
	{
		[SerializeField] private int			m_CompletedSetupVersion = 0;
		[SerializeField] private List<string>	m_SkippedSteps = new List<string>();

		public static int CompletedSetupVersion
		{
			get { return instance.m_CompletedSetupVersion; }
		}

		public static void MarkCompleted(int setupVersion)
		{
			instance.m_CompletedSetupVersion = setupVersion;
			instance.Save(true);
		}

		public static bool IsSkipped(string stepTitle)
		{
			return instance.m_SkippedSteps.Contains(stepTitle);
		}

		public static void SetSkipped(string stepTitle, bool skipped)
		{
			bool wasSkipped = instance.m_SkippedSteps.Contains(stepTitle);

			if (wasSkipped == skipped)
				return;
			if (skipped)
				instance.m_SkippedSteps.Add(stepTitle);
			else
				instance.m_SkippedSteps.Remove(stepTitle);
			instance.Save(true);
		}
	}
}
