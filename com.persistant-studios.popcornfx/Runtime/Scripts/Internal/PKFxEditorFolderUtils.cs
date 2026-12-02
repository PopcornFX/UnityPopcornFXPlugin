//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
#if UNITY_EDITOR
using UnityEditor;

namespace PopcornFX
{
	public static class PKFxEditorFolderUtils
	{
		// AssetDatabase.CreateFolder errors when the folder exists, so test every level first.
		public static bool EnsureFolder(string assetFolderPath)
		{
			if (string.IsNullOrEmpty(assetFolderPath))
				return false;

			assetFolderPath = assetFolderPath.Replace('\\', '/').TrimEnd('/');
			if (AssetDatabase.IsValidFolder(assetFolderPath))
				return true;

			string[]	folders = assetFolderPath.Split('/');
			string		current = folders[0];

			if (current != "Assets")
				return false;
			for (int i = 1; i < folders.Length; ++i)
			{
				if (folders[i].Length == 0)
					continue;

				string next = current + "/" + folders[i];

				if (!AssetDatabase.IsValidFolder(next))
				{
					if (AssetDatabase.CreateFolder(current, folders[i]).Length == 0)
						return false;
				}
				current = next;
			}
			return true;
		}

		//----------------------------------------------------------------------------

		// See PKFxSettings.UnityPackFxPath for the expected format.
		public static string NormalizePackPath(string packPath)
		{
			if (string.IsNullOrEmpty(packPath))
				return "";

			packPath = packPath.Replace('\\', '/').TrimEnd('/');
			while (packPath.StartsWith("//"))
				packPath = packPath.Substring(1);
			// The root of "Assets" is the empty path, "/" would build every asset path with a double slash.
			if (packPath.Length == 0)
				return "";
			if (!packPath.StartsWith("/"))
				packPath = "/" + packPath;
			return packPath;
		}
	}
}
#endif
