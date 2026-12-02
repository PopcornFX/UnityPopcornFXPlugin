//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using System;
using System.Collections.Generic;
using UnityEditor;
using UnityEngine;

namespace PopcornFX
{
	public struct SSetupStepResult
	{
		public IPKFxSetupStep	m_Step;
		public SSetupCheck		m_Check;
		public bool				m_Skipped;
	}

	//----------------------------------------------------------------------------

	public static class PKFxSetup
	{
		// Bump when a step is added: projects set up with an older plugin run through it again.
		public const int	kSetupVersion = 5;

		public const string	kDocumentationURL = "https://www.popcornfx.com/docs/popcornfx-v2/plugins/unity-plugin/plugin-installation/";

		private static List<IPKFxSetupStep>		m_Steps = null;
		private static List<SSetupStepResult>	m_Results = null;
		private static double					m_LastRefreshTime = 0.0;

		//----------------------------------------------------------------------------

		public static IReadOnlyList<IPKFxSetupStep> Steps
		{
			get
			{
				if (m_Steps == null)
					_BuildSteps();
				return m_Steps;
			}
		}

		//----------------------------------------------------------------------------

		private static void _BuildSteps()
		{
			m_Steps = new List<IPKFxSetupStep>();

			foreach (Type type in TypeCache.GetTypesDerivedFrom<IPKFxSetupStep>())
			{
				if (type.IsAbstract || type.IsInterface || type.IsGenericType)
					continue;
				if (type.GetConstructor(Type.EmptyTypes) == null)
				{
					Debug.LogWarning("[PopcornFX] Setup step \"" + type.FullName + "\" has no public parameterless constructor, it will be ignored.");
					continue;
				}
				try
				{
					m_Steps.Add((IPKFxSetupStep)Activator.CreateInstance(type));
				}
				catch (Exception e)
				{
					Debug.LogWarning("[PopcornFX] Could not instantiate setup step \"" + type.FullName + "\": " + e.Message);
				}
			}
			m_Steps.Sort((lhs, rhs) => lhs.Order.CompareTo(rhs.Order));
		}

		//----------------------------------------------------------------------------

		public static void InvalidateSteps()
		{
			m_Steps = null;
			m_Results = null;
		}

		//----------------------------------------------------------------------------

		public static bool IsFirstRun
		{
			get { return PKFxSetupState.CompletedSetupVersion < kSetupVersion; }
		}

		//----------------------------------------------------------------------------

		// Cached: the checks walk the asset database, and UI repaints far more often than a project changes.
		public static IReadOnlyList<SSetupStepResult> Results
		{
			get
			{
				if (m_Results == null)
					Refresh();
				return m_Results;
			}
		}

		//----------------------------------------------------------------------------

		public static void Refresh()
		{
			if (m_Results == null)
				m_Results = new List<SSetupStepResult>();
			else
				m_Results.Clear();

			foreach (IPKFxSetupStep step in Steps)
			{
				SSetupStepResult result;

				result.m_Step = step;
				result.m_Skipped = PKFxSetupState.IsSkipped(step.Title);
				result.m_Check = result.m_Skipped ? SSetupCheck.Ok() : SafeCheck(step);
				m_Results.Add(result);
			}
			m_LastRefreshTime = EditorApplication.timeSinceStartup;
		}

		//----------------------------------------------------------------------------

		public static void RefreshIfStale(double maxAgeInSeconds)
		{
			if (m_Results == null || EditorApplication.timeSinceStartup - m_LastRefreshTime > maxAgeInSeconds)
				Refresh();
		}

		//----------------------------------------------------------------------------

		public static ESetupStatus WorstStatus(List<string> issues = null)
		{
			ESetupStatus worst = ESetupStatus.Ok;

			foreach (SSetupStepResult result in Results)
			{
				if (result.m_Check.m_Status == ESetupStatus.Ok)
					continue;
				if (issues != null)
					issues.Add(result.m_Step.Title + ": " + result.m_Check.m_Message);
				if (result.m_Check.m_Status > worst)
					worst = result.m_Check.m_Status;
			}
			return worst;
		}

		//----------------------------------------------------------------------------

		// Headless entry point. Unity does not pump EditorApplication.update in
		// -batchmode -quit, so a build job has to ask for the setup explicitly:
		//   Unity -batchmode -quit -projectPath <project> -executeMethod PopcornFX.PKFxSetup.RunSetup
		public static void RunSetup()
		{
			int remaining = RunAll();

			if (remaining == 0)
			{
				Debug.Log("[PopcornFX] Setup: the project is ready.");
				return;
			}

			List<string> issues = new List<string>();

			WorstStatus(issues);
			Debug.LogError("[PopcornFX] Setup: " + remaining + " step(s) still need attention:\n - " + string.Join("\n - ", issues.ToArray()));
		}

		//----------------------------------------------------------------------------

		// Never shows a dialog, this has to stay callable from batch mode.
		public static int RunAll()
		{
			bool	needsReimport = false;
			bool	needsRestart = false;
			int		remaining = 0;

			foreach (IPKFxSetupStep step in Steps)
			{
				if (PKFxSetupState.IsSkipped(step.Title))
					continue;
				if (SafeCheck(step).m_Status == ESetupStatus.Ok)
					continue;

				if (!step.CanAutoFix)
				{
					++remaining;
					continue;
				}

				SSetupFix fix = SafeFix(step);

				if (!fix.m_Success)
				{
					++remaining;
					Debug.LogWarning("[PopcornFX] Setup: could not fix \"" + step.Title + "\"" + (string.IsNullOrEmpty(fix.m_Message) ? "." : ": " + fix.m_Message));
					continue;
				}
				needsReimport |= fix.m_NeedsReimport;
				needsRestart |= fix.m_NeedsRestart;
				if (!string.IsNullOrEmpty(fix.m_Message))
					Debug.Log("[PopcornFX] Setup: " + fix.m_Message);
			}

			if (needsReimport)
				AssetDatabase.Refresh();
			if (needsRestart)
				Debug.LogWarning("[PopcornFX] Setup: some settings will only take effect once the project is re-opened.");
			m_Results = null;
			return remaining;
		}

		//----------------------------------------------------------------------------

		public static SSetupCheck SafeCheck(IPKFxSetupStep step)
		{
			try
			{
				return step.Check();
			}
			catch (Exception e)
			{
				Debug.LogException(e);
				return SSetupCheck.Error("The check failed with an exception, see the console.");
			}
		}

		//----------------------------------------------------------------------------

		public static SSetupFix SafeFix(IPKFxSetupStep step)
		{
			try
			{
				return step.Fix();
			}
			catch (Exception e)
			{
				Debug.LogException(e);
				return SSetupFix.Failed("The fix failed with an exception, see the console.");
			}
		}
	}
}
