//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
#if UNITY_EDITOR
using System;
using System.Reflection;
using UnityEditor;
using UnityEngine;

namespace PopcornFX
{
	// ShaderGraphProjectSettings is an internal type of the ShaderGraph package, which this
	// assembly cannot reference, hence the reflection.
	public static class PKFxShadergraphSettingSetter
	{
		public const int	kVariantLimit = 32768;

		private const string	kAssemblyPrefix = "Unity.ShaderGraph.Editor";
		private const string	kSettingsTypeName = "UnityEditor.ShaderGraph.ShaderGraphProjectSettings";
		private const string	kPreferencesTypeName = "UnityEditor.ShaderGraph.ShaderGraphPreferences";

		//----------------------------------------------------------------------------

		public static bool IsShaderGraphAvailable
		{
			get { return _GetShaderGraphAssembly() != null; }
		}

		//----------------------------------------------------------------------------

		public static bool TryGetVariantLimit(out int limit, out bool isOverridden)
		{
			limit = 0;
			isOverridden = false;

			Type	settingsType;
			object	instance = _GetSettingsInstance(out settingsType);

			// SerializedObject owns native memory and this runs on a repaint timer.
			using (SerializedObject serialized = _GetSerializedSettings(instance, settingsType))
			{
				if (serialized == null)
					return false;

				SerializedProperty	limitProperty = serialized.FindProperty("shaderVariantLimit");
				SerializedProperty	overrideProperty = serialized.FindProperty("overrideShaderVariantLimit");

				if (limitProperty == null || overrideProperty == null)
					return false;
				limit = limitProperty.intValue;
				isOverridden = overrideProperty.boolValue;
			}
			return true;
		}

		//----------------------------------------------------------------------------

		// False means the limit could not be applied: shaders compile with variants missing.
		public static bool SetVariantCount()
		{
			if (_GetShaderGraphAssembly() == null)
				return true;

			Type	settingsType;
			object	instance = _GetSettingsInstance(out settingsType);

			using (SerializedObject serialized = _GetSerializedSettings(instance, settingsType))
			{
				if (serialized == null)
				{
					Debug.LogWarning("[PopcornFX] Could not reach the ShaderGraph project settings. Set \"Shader Variant Limit\" to " + kVariantLimit + " by hand in Project Settings > Shader Graph.");
					return false;
				}

				SerializedProperty	limitProperty = serialized.FindProperty("shaderVariantLimit");
				SerializedProperty	overrideProperty = serialized.FindProperty("overrideShaderVariantLimit");
				bool				dirty = false;

				if (limitProperty != null && limitProperty.intValue < kVariantLimit)
				{
					limitProperty.intValue = kVariantLimit;
					dirty = true;
				}
				if (overrideProperty != null && !overrideProperty.boolValue)
				{
					overrideProperty.boolValue = true;
					dirty = true;
				}
				if (dirty)
				{
					serialized.ApplyModifiedProperties();
					_SaveSettings(instance, settingsType);
				}
			}
			_RaisePreviewVariantLimit();
			return true;
		}

		//----------------------------------------------------------------------------

		private static Assembly _GetShaderGraphAssembly()
		{
			foreach (Assembly assembly in AppDomain.CurrentDomain.GetAssemblies())
			{
				if (assembly.FullName.StartsWith(kAssemblyPrefix))
					return assembly;
			}
			return null;
		}

		//----------------------------------------------------------------------------

		private static object _GetSettingsInstance(out Type settingsType)
		{
			settingsType = null;

			Assembly assembly = _GetShaderGraphAssembly();

			if (assembly == null)
				return null;
			settingsType = assembly.GetType(kSettingsTypeName);
			if (settingsType == null || settingsType.BaseType == null)
				return null;

			// ScriptableSingleton<T>.instance
			MethodInfo getInstance = settingsType.BaseType.GetMethod("get_instance");

			return getInstance != null ? getInstance.Invoke(null, null) : null;
		}

		//----------------------------------------------------------------------------

		private static SerializedObject _GetSerializedSettings(object instance, Type settingsType)
		{
			if (instance == null || settingsType == null)
				return null;

			MethodInfo getSerializedObject = settingsType.GetMethod("GetSerializedObject", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);

			return getSerializedObject != null ? getSerializedObject.Invoke(instance, null) as SerializedObject : null;
		}

		//----------------------------------------------------------------------------

		private static void _SaveSettings(object instance, Type settingsType)
		{
			MethodInfo save = settingsType.GetMethod("Save", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic, null, Type.EmptyTypes, null);

			if (save != null)
			{
				save.Invoke(instance, null);
				return;
			}

			// Older ShaderGraph versions only expose the ScriptableSingleton overload.
			save = settingsType.GetMethod("Save", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic, null, new Type[] { typeof(bool) }, null);
			if (save == null && settingsType.BaseType != null)
				save = settingsType.BaseType.GetMethod("Save", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic, null, new Type[] { typeof(bool) }, null);
			if (save != null)
				save.Invoke(instance, new object[] { true });
		}

		//----------------------------------------------------------------------------

		// The graph preview uses its own limit, which is capped by the project one.
		private static void _RaisePreviewVariantLimit()
		{
			Assembly assembly = _GetShaderGraphAssembly();
			Type preferencesType = assembly != null ? assembly.GetType(kPreferencesTypeName) : null;

			if (preferencesType == null)
				return;

			PropertyInfo property = preferencesType.GetProperty("previewVariantLimit", BindingFlags.NonPublic | BindingFlags.Static)
								 ?? preferencesType.GetProperty("variantLimit", BindingFlags.NonPublic | BindingFlags.Static);

			if (property == null || !property.CanRead || !property.CanWrite)
				return;
			if ((int)property.GetValue(null) < kVariantLimit)
				property.SetValue(null, kVariantLimit);
		}
	}
}
#endif
