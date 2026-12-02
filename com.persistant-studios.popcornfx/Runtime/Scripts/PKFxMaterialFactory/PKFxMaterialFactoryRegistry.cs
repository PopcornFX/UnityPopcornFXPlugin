//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
#if UNITY_EDITOR
using System;
using System.Collections.Generic;
using UnityEditor;
using UnityEngine;

namespace PopcornFX
{
	// The render pipeline packages cannot be referenced from here, so they register themselves.
	// Registration must stay free of side effects: it runs during domain reload, before the
	// asset database is usable.
	public static class PKFxMaterialFactoryRegistry
	{
		public struct SFactoryEntry
		{
			public Type								m_Type;
			public PKFxMaterialFactory.FactoryType	m_FactoryType;
			public string							m_AssetName;
		}

		public const string	kFactoryFolder = "Assets/Resources";
		public const string	kAssetExtension = ".asset";

		private static Dictionary<PKFxSettings.ERenderPipeline, SFactoryEntry>	m_Entries = new Dictionary<PKFxSettings.ERenderPipeline, SFactoryEntry>();

		//----------------------------------------------------------------------------

		public static void Register(PKFxSettings.ERenderPipeline pipeline, Type factoryType, PKFxMaterialFactory.FactoryType type, string assetName)
		{
			if (factoryType == null || !typeof(PKFxMaterialFactory).IsAssignableFrom(factoryType))
			{
				Debug.LogError("[PopcornFX] Cannot register \"" + (factoryType != null ? factoryType.FullName : "null") + "\" as a material factory, it does not derive from PKFxMaterialFactory.");
				return;
			}
			m_Entries[pipeline] = new SFactoryEntry { m_Type = factoryType, m_FactoryType = type, m_AssetName = assetName };
		}

		//----------------------------------------------------------------------------

		public static bool TryGetEntry(PKFxSettings.ERenderPipeline pipeline, out SFactoryEntry entry)
		{
			return m_Entries.TryGetValue(pipeline, out entry);
		}

		//----------------------------------------------------------------------------

		public static string GetAssetPath(PKFxSettings.ERenderPipeline pipeline)
		{
			SFactoryEntry entry;

			if (!TryGetEntry(pipeline, out entry))
				return null;
			return kFactoryFolder + "/" + entry.m_AssetName + kAssetExtension;
		}

		//----------------------------------------------------------------------------

		// Deterministic path on purpose: repeated runs must not scatter factory assets around.
		public static PKFxMaterialFactory GetOrCreateAsset(PKFxSettings.ERenderPipeline pipeline)
		{
			SFactoryEntry entry;

			if (!TryGetEntry(pipeline, out entry))
				return null;

			string				path = GetAssetPath(pipeline);
			PKFxMaterialFactory	existing = AssetDatabase.LoadAssetAtPath(path, entry.m_Type) as PKFxMaterialFactory;

			if (existing != null)
				return existing;
			return CreateAsset(pipeline, path);
		}

		//----------------------------------------------------------------------------

		public static PKFxMaterialFactory CreateAsset(PKFxSettings.ERenderPipeline pipeline, string path)
		{
			SFactoryEntry entry;

			if (!TryGetEntry(pipeline, out entry))
			{
				Debug.LogError("[PopcornFX] No material factory registered for the " + pipeline + " render pipeline.");
				return null;
			}

			string folder = System.IO.Path.GetDirectoryName(path).Replace('\\', '/');

			if (!PKFxEditorFolderUtils.EnsureFolder(folder))
			{
				Debug.LogError("[PopcornFX] Could not create the folder \"" + folder + "\", the material factory has to be created under \"Assets\".");
				return null;
			}

			// CreateInstance applies the script default references: that is where the bindings come from.
			PKFxMaterialFactory factory = ScriptableObject.CreateInstance(entry.m_Type) as PKFxMaterialFactory;

			if (factory == null)
				return null;
			factory.m_FactoryType = entry.m_FactoryType;
			factory.SetupFallBackFeatureBinding();

			AssetDatabase.CreateAsset(factory, path);
			AssetDatabase.SaveAssets();
			return factory;
		}
	}
}
#endif
