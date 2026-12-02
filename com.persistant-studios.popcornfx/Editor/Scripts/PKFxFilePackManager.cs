//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using UnityEngine;
using UnityEditor;
using System.IO;
using System;
using System.Collections.Generic;

namespace PopcornFX
{
	[InitializeOnLoad]
	public class PKFxFilePackManager : AssetPostprocessor
	{
		static private bool m_DllLoaded = false;
		static private List<PKFxEmitter> m_FxsToRestart = new List<PKFxEmitter>();

		//----------------------------------------------------------------------------

		static PKFxFilePackManager()
		{
			EditorApplication.update += Update;
#if UNITY_2018_1_OR_NEWER
			EditorApplication.quitting += Quit;
#endif
		}

		static bool Initialize()
		{
			if (Application.isPlaying && !PKFxSettings.EnableHotreloadInPlayMode)
				return false;
			if (PKFxManager.IsDllLoaded())
			{
				PKFxManager.StartupPopcorn(false);
				PKFxManager.StartupPopcornFileWatcher(PKFxSettings.EnableEffectHotreload);
				m_DllLoaded = true;

				PKFxEditorFolderUtils.EnsureFolder(PKFxSettings.UnityPackFxRoot);

				return true;
			}
			return false;
		}


		//----------------------------------------------------------------------------

		static void Update()
		{
			if (Application.isPlaying && !PKFxSettings.EnableHotreloadInPlayMode)
				return;
			if (m_DllLoaded == false)
			{
				if (Initialize() == false)
					return;
			}

			List<string> updatedAssets = PKFxManager.PullEffectChangeIFN();

			// Restart effects from the previous update:
			foreach (PKFxEmitter effect in m_FxsToRestart)
			{
				effect.StartEffect();
			}
			m_FxsToRestart.Clear();
			if (Application.isPlaying && updatedAssets != null)
			{
				// Get the list of effects currently running:
				foreach (KeyValuePair<int, PKFxEmitter> effect in PKFxEmitter.g_ListEffects)
				{
					foreach (string curAsset in updatedAssets)
					{
						if (effect.Value.EffectAsset.AssetVirtualPath == curAsset)
						{
							m_FxsToRestart.Add(effect.Value);
						}
					}
				}
				// UnloadEffect kills and unloads each effect that has been updated:
				foreach (string curAsset in updatedAssets)
				{
					PKFxManager.UnloadEffect(curAsset);
				}
			}

			// We can display the PopcornFX logs here for baking errors:
			PKFxLogger.LogUpdate(PKFxManager.EPopcornLogLevels.Level_Info);
		}

		//----------------------------------------------------------------------------

		static void Quit()
		{
			EditorApplication.update -= Update;
#if UNITY_2018_1_OR_NEWER
			EditorApplication.quitting -= Quit;
#endif
		}

		//----------------------------------------------------------------------------

		static void OnPostprocessAllAssets(string[] importedAssets, string[] deletedAssets, string[] movedAssets, string[] movedFromAssetPaths)
		{
			foreach (string str in importedAssets)
			{
				PKFxAssetCreationUtils.NotifyAssetPostProcess(str);
			}
		}
	}
}
