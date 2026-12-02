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
	// Particles render on their own layers so that each camera only sees the batches
	// billboarded for it. Those layers come out of the project user layer budget.
	public class PKFxStep_Layers : IPKFxSetupStep
	{
		public const string	kSortingLayer = "PopcornFX";
		public const string	kSortingLayerUI = "PopcornFXUI";

		// Layers 0 to 7 are reserved by Unity.
		public const int	kFirstUserLayer = 8;

		public string Title { get { return "Rendering layers"; } }
		public string Description { get { return "Dedicated layers and sorting layers used to route particle batches to the right camera."; } }
		public int Order { get { return PKFxSetupOrder.Rendering + 10; } }
		public bool CanAutoFix { get { return true; } }

		//----------------------------------------------------------------------------

		public SSetupCheck Check()
		{
			SerializedObject tagManager = _LoadTagManager();

			if (tagManager == null)
				return SSetupCheck.Warning("Could not open ProjectSettings/TagManager.asset.");

			List<string>	missingLayers = _GetMissingCameraLayers(tagManager);
			List<string>	missingSortingLayers = _GetMissingSortingLayers(tagManager);

			if (missingLayers.Count == 0 && missingSortingLayers.Count == 0)
				return SSetupCheck.Ok();

			int freeSlots = _CountFreeUserLayerSlots(tagManager);

			if (missingLayers.Count > freeSlots)
				return SSetupCheck.Error("Needs " + missingLayers.Count + " user layer(s) (" + string.Join(", ", missingLayers.ToArray()) + ") but only " + freeSlots + " slot(s) are free. Free some layers in the tag manager first.");

			string message = "";

			if (missingLayers.Count != 0)
				message += "Will use " + missingLayers.Count + " of the " + freeSlots + " free user layer slots: " + string.Join(", ", missingLayers.ToArray()) + ".";
			if (missingSortingLayers.Count != 0)
				message += (message.Length != 0 ? " " : "") + "Will add the sorting layer(s): " + string.Join(", ", missingSortingLayers.ToArray()) + ".";
			return SSetupCheck.Error(message);
		}

		//----------------------------------------------------------------------------

		public SSetupFix Fix()
		{
			SerializedObject tagManager = _LoadTagManager();

			if (tagManager == null)
				return SSetupFix.Failed("Could not open ProjectSettings/TagManager.asset.");

			List<string>	missingLayers = _GetMissingCameraLayers(tagManager);
			int				freeSlots = _CountFreeUserLayerSlots(tagManager);

			if (missingLayers.Count > freeSlots)
				return SSetupFix.Failed("Needs " + missingLayers.Count + " user layer(s) but only " + freeSlots + " slot(s) are free.");

			// Before "Default" on a first run so that particles sort behind the geometry, appended
			// afterwards: index 0 would reorder the layers the project already had.
			bool isFirst = PKFxSetup.IsFirstRun;

			AddSortingLayerIFN(kSortingLayer, isFirst);
			AddSortingLayerIFN(kSortingLayerUI, isFirst);
			AddCameraLayersIFN();
			return SSetupFix.Applied("Set up the PopcornFX rendering layers.");
		}

		//----------------------------------------------------------------------------

		public static List<string> GetRequiredCameraLayers()
		{
			List<string> layers = new List<string>();

			for (int i = 0; i < PKFxSettings.MaxCameraSupport && i < PKFxManager.CameraLayers.Length; ++i)
				layers.Add(PKFxManager.CameraLayers[i]);
			if (PKFxSettings.EnableEditorCamera)
				layers.Add(PKFxManager.EditorCameraLayer);
			if (PKFxSettings.EnableDistortion)
				layers.Add(PKFxManager.DistortionLayer);
			return layers;
		}

		//----------------------------------------------------------------------------

		public static void AddSortingLayerIFN(string layerName, bool isFirst)
		{
			SerializedObject tagsAndLayersManager = _LoadTagManager();

			if (tagsAndLayersManager == null)
				return;

			SerializedProperty sortingLayersProp = tagsAndLayersManager.FindProperty("m_SortingLayers");

			for (int i = 0; i < sortingLayersProp.arraySize; ++i)
			{
				SerializedProperty layer = sortingLayersProp.GetArrayElementAtIndex(i);

				if (layer.FindPropertyRelative("name").stringValue == layerName)
					return;
			}

			int index = isFirst ? 0 : sortingLayersProp.arraySize;

			sortingLayersProp.InsertArrayElementAtIndex(index);

			SerializedProperty newLayer = sortingLayersProp.GetArrayElementAtIndex(index);

			newLayer.FindPropertyRelative("uniqueID").intValue = UnityEngine.Random.Range(int.MinValue, int.MaxValue);
			newLayer.FindPropertyRelative("name").stringValue = layerName;
			tagsAndLayersManager.ApplyModifiedProperties();
			Debug.Log("[PopcornFX] Adding the sorting layer \"" + layerName + "\" " + (isFirst ? "before" : "after") + " \"Default\"");
		}

		//----------------------------------------------------------------------------

		public static void AddCameraLayersIFN()
		{
			if (PKFxSettings.ManualCameraLayer)
				return;

			SerializedObject tagsAndLayersManager = _LoadTagManager();

			if (tagsAndLayersManager == null)
				return;

			SerializedProperty	layersProp = tagsAndLayersManager.FindProperty("layers");
			List<string>		layersToAdd = GetRequiredCameraLayers();

			// Release the layers we own but no longer need, they are part of the user budget.
			for (int i = 0; i < layersProp.arraySize; ++i)
			{
				SerializedProperty layer = layersProp.GetArrayElementAtIndex(i);

				if (layer == null || layer.stringValue.Length == 0)
					continue;

				int cameraLayerIdx = Array.IndexOf(PKFxManager.CameraLayers, layer.stringValue);

				if (cameraLayerIdx != -1 && cameraLayerIdx >= PKFxSettings.MaxCameraSupport)
					layer.stringValue = "";
				else if (PKFxManager.EditorCameraLayer == layer.stringValue && !PKFxSettings.EnableEditorCamera)
					layer.stringValue = "";
				else if (PKFxManager.DistortionLayer == layer.stringValue && !PKFxSettings.EnableDistortion)
					layer.stringValue = "";

				int toAddIdx = layersToAdd.IndexOf(layer.stringValue);

				if (toAddIdx != -1)
					layersToAdd.RemoveAt(toAddIdx);
			}

			for (int i = layersProp.arraySize - 1; i >= kFirstUserLayer && layersToAdd.Count != 0; --i)
			{
				SerializedProperty layer = layersProp.GetArrayElementAtIndex(i);

				if (layer != null && layer.stringValue.Length == 0)
				{
					layer.stringValue = layersToAdd[0];
					layersToAdd.RemoveAt(0);
				}
			}
			tagsAndLayersManager.ApplyModifiedProperties();

			if (layersToAdd.Count != 0)
				Debug.LogWarning("[PopcornFX] Could not add the layer(s) " + string.Join(", ", layersToAdd.ToArray()) + ", the project has no free user layer left.");
		}

		//----------------------------------------------------------------------------

		private static SerializedObject _LoadTagManager()
		{
			UnityEngine.Object[] tagManager = AssetDatabase.LoadAllAssetsAtPath("ProjectSettings/TagManager.asset");

			if (tagManager.Length == 0)
				return null;
			return new SerializedObject(tagManager[0]);
		}

		//----------------------------------------------------------------------------

		private static List<string> _GetMissingCameraLayers(SerializedObject tagManager)
		{
			List<string> missing = GetRequiredCameraLayers();

			if (PKFxSettings.ManualCameraLayer)
			{
				missing.Clear();
				return missing;
			}

			SerializedProperty layersProp = tagManager.FindProperty("layers");

			for (int i = 0; i < layersProp.arraySize; ++i)
				missing.Remove(layersProp.GetArrayElementAtIndex(i).stringValue);
			return missing;
		}

		//----------------------------------------------------------------------------

		private static List<string> _GetMissingSortingLayers(SerializedObject tagManager)
		{
			SerializedProperty	sortingLayersProp = tagManager.FindProperty("m_SortingLayers");
			List<string>		missing = new List<string> { kSortingLayer, kSortingLayerUI };

			for (int i = 0; i < sortingLayersProp.arraySize; ++i)
				missing.Remove(sortingLayersProp.GetArrayElementAtIndex(i).FindPropertyRelative("name").stringValue);
			return missing;
		}

		//----------------------------------------------------------------------------

		private static int _CountFreeUserLayerSlots(SerializedObject tagManager)
		{
			SerializedProperty	layersProp = tagManager.FindProperty("layers");
			int					free = 0;

			for (int i = kFirstUserLayer; i < layersProp.arraySize; ++i)
			{
				if (layersProp.GetArrayElementAtIndex(i).stringValue.Length == 0)
					++free;
			}
			return free;
		}
	}
}
