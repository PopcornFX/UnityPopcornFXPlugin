//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using System.Collections.Generic;
using UnityEditor;
using UnityEngine;

namespace PopcornFX
{
	public class PKFxSetupWizard : EditorWindow
	{
		private enum EPendingAction
		{
			None,
			Fix,
			FixAll,
			Skip,
			Unskip,
			Refresh,
		}

		private Vector2			m_ScrollPosition = Vector2.zero;
		private EPendingAction	m_PendingAction = EPendingAction.None;
		private IPKFxSetupStep	m_PendingStep = null;
		private bool			m_Initialized = false;

		private static GUIStyle	m_TitleStyle = null;
		private static GUIStyle	m_MessageStyle = null;
		private static GUIStyle	m_DescriptionStyle = null;

		//----------------------------------------------------------------------------

		[MenuItem("Window/PopcornFX/Setup")]
		static void OpenMenu()
		{
			Open();
		}

		//----------------------------------------------------------------------------

		public static PKFxSetupWizard Open()
		{
			PKFxSetupWizard window = GetWindow<PKFxSetupWizard>("PopcornFX Setup");

			window.minSize = new Vector2(560.0f, 420.0f);
			_EnsureOnScreen(window);
			window.Focus();
			window.Repaint();
			return window;
		}

		//----------------------------------------------------------------------------

		// The position restored from the layout can sit on a monitor that is no longer connected.
		private static void _EnsureOnScreen(EditorWindow window)
		{
			Rect	mainWindow = EditorGUIUtility.GetMainWindowPosition();
			Rect	position = window.position;

			if (mainWindow.Overlaps(position))
				return;

			position.width = Mathf.Max(position.width, window.minSize.x);
			position.height = Mathf.Max(position.height, window.minSize.y);
			position.x = mainWindow.x + (mainWindow.width - position.width) * 0.5f;
			position.y = mainWindow.y + (mainWindow.height - position.height) * 0.5f;
			window.position = position;
		}

		//----------------------------------------------------------------------------

		void OnDestroy()
		{
			// Closing counts as done, whatever was applied. What is left stays in the settings banner.
			PKFxSetupState.MarkCompleted(PKFxSetup.kSetupVersion);
		}

		//----------------------------------------------------------------------------

		void OnEnable()
		{
			m_Initialized = true;
			PKFxSetup.Refresh();
		}

		//----------------------------------------------------------------------------

		// OnFocus can fire while the window is still being created, before OnEnable.
		void OnFocus()
		{
			if (m_Initialized)
				PKFxSetup.Refresh();
		}

		//----------------------------------------------------------------------------

		void OnGUI()
		{
			_BuildStylesIFN();
			_DrawHeader();

			IReadOnlyList<SSetupStepResult> results = PKFxSetup.Results;

			m_ScrollPosition = EditorGUILayout.BeginScrollView(m_ScrollPosition);
			if (results.Count == 0)
				EditorGUILayout.HelpBox("No setup step was found. The PopcornFX editor assembly may have failed to compile, check the console.", MessageType.Error);
			for (int i = 0; i < results.Count; ++i)
				_DrawStep(results[i]);
			EditorGUILayout.EndScrollView();

			_DrawFooter();

			// Deferred: a fix rebuilds the result list, which cannot happen while the layout uses it.
			_ProcessPendingAction();
		}

		//----------------------------------------------------------------------------

		private void _DrawHeader()
		{
			EditorGUILayout.Space();
			EditorGUILayout.LabelField("PopcornFX project setup", m_TitleStyle);

			List<string>	issues = new List<string>();
			ESetupStatus	worst = PKFxSetup.WorstStatus(issues);

			if (worst == ESetupStatus.Ok)
				EditorGUILayout.HelpBox("This project is ready to use PopcornFX.", MessageType.Info);
			else
				EditorGUILayout.HelpBox(issues.Count + " item(s) need attention before effects render correctly.", _ToMessageType(worst));
			EditorGUILayout.Space();
		}

		//----------------------------------------------------------------------------

		private void _DrawStep(SSetupStepResult result)
		{
			EditorGUILayout.BeginVertical(EditorStyles.helpBox);
			EditorGUILayout.BeginHorizontal();

			GUIContent icon = _GetStatusIcon(result.m_Skipped ? ESetupStatus.Warning : result.m_Check.m_Status);

			if (icon != null && icon.image != null)
				GUILayout.Label(icon, GUILayout.Width(20.0f), GUILayout.Height(20.0f));
			GUILayout.Label(result.m_Step.Title, EditorStyles.boldLabel);

			GUILayout.FlexibleSpace();

			if (result.m_Skipped)
			{
				if (GUILayout.Button("Unskip", GUILayout.Width(70.0f)))
					_Schedule(EPendingAction.Unskip, result.m_Step);
			}
			else if (result.m_Check.m_Status != ESetupStatus.Ok)
			{
				if (GUILayout.Button("Fix", GUILayout.Width(70.0f)))
					_Schedule(EPendingAction.Fix, result.m_Step);
				if (GUILayout.Button("Skip", GUILayout.Width(70.0f)))
					_Schedule(EPendingAction.Skip, result.m_Step);
			}
			else
			{
				IPKFxSetupOptionalFix optional = result.m_Step as IPKFxSetupOptionalFix;

				if (optional != null && GUILayout.Button(optional.OptionalFixLabel, GUILayout.Width(90.0f)))
					_Schedule(EPendingAction.Fix, result.m_Step);
			}
			EditorGUILayout.EndHorizontal();

			if (result.m_Skipped)
				GUILayout.Label("Skipped for this project.", m_DescriptionStyle);
			else
			{
				GUILayout.Label(result.m_Step.Description, m_DescriptionStyle);
				if (!string.IsNullOrEmpty(result.m_Check.m_Message))
					GUILayout.Label(result.m_Check.m_Message, m_MessageStyle);
			}
			EditorGUILayout.EndVertical();
		}

		//----------------------------------------------------------------------------

		private void _DrawFooter()
		{
			EditorGUILayout.Space();
			EditorGUILayout.BeginHorizontal();

			if (GUILayout.Button("Documentation", GUILayout.Width(120.0f)))
				Application.OpenURL(PKFxSetup.kDocumentationURL);
			if (GUILayout.Button("Re-check", GUILayout.Width(90.0f)))
				_Schedule(EPendingAction.Refresh, null);

			GUILayout.FlexibleSpace();

			if (GUILayout.Button("Fix all", GUILayout.Width(90.0f)))
				_Schedule(EPendingAction.FixAll, null);
			if (GUILayout.Button("Close", GUILayout.Width(90.0f)))
				Close();
			EditorGUILayout.EndHorizontal();
			EditorGUILayout.Space();
		}

		//----------------------------------------------------------------------------

		private void _Schedule(EPendingAction action, IPKFxSetupStep step)
		{
			m_PendingAction = action;
			m_PendingStep = step;
		}

		//----------------------------------------------------------------------------

		private void _ProcessPendingAction()
		{
			if (m_PendingAction == EPendingAction.None)
				return;

			EPendingAction	action = m_PendingAction;
			IPKFxSetupStep	step = m_PendingStep;

			m_PendingAction = EPendingAction.None;
			m_PendingStep = null;

			if (action == EPendingAction.Fix)
				_ApplyFix(step);
			else if (action == EPendingAction.FixAll)
				PKFxSetup.RunAll();
			else if (action == EPendingAction.Skip)
				PKFxSetupState.SetSkipped(step.Title, true);
			else if (action == EPendingAction.Unskip)
				PKFxSetupState.SetSkipped(step.Title, false);

			PKFxSetup.Refresh();
			Repaint();
		}

		//----------------------------------------------------------------------------

		private void _ApplyFix(IPKFxSetupStep step)
		{
			SSetupFix fix = PKFxSetup.SafeFix(step);

			if (fix.m_Success)
			{
				if (!string.IsNullOrEmpty(fix.m_Message))
					Debug.Log("[PopcornFX] Setup: " + fix.m_Message);
				if (fix.m_NeedsReimport)
					AssetDatabase.Refresh();
				if (fix.m_NeedsRestart)
					EditorUtility.DisplayDialog("PopcornFX Setup", "This change will only take effect once the project is re-opened.", "OK");
			}
			else if (!string.IsNullOrEmpty(fix.m_Message))
				EditorUtility.DisplayDialog("PopcornFX Setup", fix.m_Message, "OK");
		}

		//----------------------------------------------------------------------------

		private static MessageType _ToMessageType(ESetupStatus status)
		{
			if (status == ESetupStatus.Error)
				return MessageType.Error;
			if (status == ESetupStatus.Warning || status == ESetupStatus.NeedsUser)
				return MessageType.Warning;
			return MessageType.Info;
		}

		//----------------------------------------------------------------------------

		private static GUIContent _GetStatusIcon(ESetupStatus status)
		{
			if (status == ESetupStatus.Ok)
				return EditorGUIUtility.IconContent("TestPassed");
			if (status == ESetupStatus.Error)
				return EditorGUIUtility.IconContent("console.erroricon");
			if (status == ESetupStatus.Warning)
				return EditorGUIUtility.IconContent("console.warnicon");
			return EditorGUIUtility.IconContent("console.infoicon");
		}

		//----------------------------------------------------------------------------

		private static void _BuildStylesIFN()
		{
			if (m_TitleStyle != null)
				return;

			m_TitleStyle = new GUIStyle(EditorStyles.largeLabel);
			m_TitleStyle.fontStyle = FontStyle.Bold;

			m_MessageStyle = new GUIStyle(EditorStyles.label);
			m_MessageStyle.wordWrap = true;

			m_DescriptionStyle = new GUIStyle(EditorStyles.miniLabel);
			m_DescriptionStyle.wordWrap = true;
		}
	}
}
