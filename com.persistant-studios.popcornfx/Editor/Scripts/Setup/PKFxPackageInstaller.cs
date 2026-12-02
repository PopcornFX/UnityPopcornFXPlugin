//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using System.IO;
using UnityEditor;
using UnityEditor.PackageManager;
using UnityEditor.PackageManager.Requests;
using UnityEngine;
using PackageInfo = UnityEditor.PackageManager.PackageInfo;

namespace PopcornFX
{
	public static class PKFxPackageInstaller
	{
		public const string	kBasePackage = "com.persistant-studios.popcornfx";
		public const string	kURPPackage = "com.persistant-studios.popcornfx.urp";
		public const string	kHDRPPackage = "com.persistant-studios.popcornfx.hdrp";

		private const string		kPathQuery = "path=";

		private static AddRequest	m_Request = null;
		private static string		m_RequestPackage = null;

		//----------------------------------------------------------------------------

		public static PackageInfo GetPackage(string packageName)
		{
			foreach (PackageInfo package in PackageInfo.GetAllRegisteredPackages())
			{
				if (package.name == packageName)
					return package;
			}
			return null;
		}

		//----------------------------------------------------------------------------

		public static PackageInfo BasePackage
		{
			get { return GetPackage(kBasePackage); }
		}

		//----------------------------------------------------------------------------

		// Null when the pipeline needs no additional PopcornFX package.
		public static string GetRequiredPackage(PKFxSettings.ERenderPipeline pipeline)
		{
			if (pipeline == PKFxSettings.ERenderPipeline.URP)
				return kURPPackage;
			if (pipeline == PKFxSettings.ERenderPipeline.HDRP)
				return kHDRPPackage;
			return null;
		}

		//----------------------------------------------------------------------------

		public static bool IsInstalling
		{
			get { return m_Request != null; }
		}

		//----------------------------------------------------------------------------

		// Same repository and same revision as the base package, only the "path" query changes.
		// Keeping the revision is what stops the render pipeline package drifting from the base.
		public static bool TryDeriveGitURL(PackageInfo basePackage, string targetPackage, out string url)
		{
			url = null;

			if (basePackage == null || string.IsNullOrEmpty(basePackage.packageId))
				return false;

			int separator = basePackage.packageId.IndexOf('@');

			if (separator < 0)
				return false;

			string source = basePackage.packageId.Substring(separator + 1);

			if (!_LooksLikeGitURL(source))
				return false;

			string	revision = "";
			int		hash = source.IndexOf('#');

			if (hash >= 0)
			{
				revision = source.Substring(hash);
				source = source.Substring(0, hash);
			}

			int pathStart = source.IndexOf(kPathQuery);

			if (pathStart >= 0)
			{
				int		valueStart = pathStart + kPathQuery.Length;
				int		pathEnd = source.IndexOf('&', pathStart);
				string	tail = pathEnd >= 0 ? source.Substring(pathEnd) : "";

				// Only the last segment names the package, the packages can sit in a subdirectory of the repository.
				string	basePath = source.Substring(valueStart, (pathEnd >= 0 ? pathEnd : source.Length) - valueStart).TrimEnd('/');
				int		lastSeparator = basePath.LastIndexOf('/');
				string	parent = lastSeparator > 0 ? basePath.Substring(0, lastSeparator) : "";

				source = source.Substring(0, pathStart) + kPathQuery + parent + "/" + targetPackage + tail;
			}
			else
				source += (source.Contains("?") ? "&" : "?") + kPathQuery + "/" + targetPackage;
			url = source + revision;
			return true;
		}

		//----------------------------------------------------------------------------

		private static bool _LooksLikeGitURL(string source)
		{
			if (source.Contains("://"))
				return true;

			// scp-like SSH remote, git@host:owner/repo.git
			int at = source.IndexOf('@');

			return at > 0 && source.IndexOf(':', at) > at;
		}

		//----------------------------------------------------------------------------

		// Needs the user, so it must never be reached from a headless run.
		public static bool Install(string targetPackage)
		{
			if (IsInstalling)
			{
				EditorUtility.DisplayDialog("PopcornFX Setup", "A package install is already in progress.", "OK");
				return false;
			}

			PackageInfo	basePackage = BasePackage;
			string		gitURL;

			if (basePackage == null)
			{
				EditorUtility.DisplayDialog("PopcornFX Setup", "The PopcornFX plugin is not installed as a package, so " + targetPackage + " cannot be installed automatically.", "OK");
				return false;
			}

			if (basePackage.source == PackageSource.Git && TryDeriveGitURL(basePackage, targetPackage, out gitURL))
			{
				if (!EditorUtility.DisplayDialog("PopcornFX Setup", "The plugin was installed from git, so " + targetPackage + " can be added from the same repository and revision:\n\n" + gitURL, "Add", "Cancel"))
					return false;
				_StartAdd(gitURL, targetPackage);
				return true;
			}
			return _InstallFromLocalCopy(basePackage, targetPackage);
		}

		//----------------------------------------------------------------------------

		private static bool _InstallFromLocalCopy(PackageInfo basePackage, string targetPackage)
		{
			string	startFolder = _GetSiblingFolder(basePackage);
			int		choice = EditorUtility.DisplayDialogComplex("PopcornFX Setup",
						targetPackage + " has to be installed from a local copy.\n\n" +
						"Point at the package folder, the one holding its package.json, or at its .tgz archive. Both come with the plugin download.",
						"Select a folder", "Cancel", "Select a .tgz");

			if (choice == 1)
				return false;

			string path;

			if (choice == 0)
			{
				path = EditorUtility.OpenFolderPanel("Select the " + targetPackage + " folder", startFolder, "");
				if (string.IsNullOrEmpty(path))
					return false;
				if (!_IsPackageFolder(path, targetPackage))
				{
					EditorUtility.DisplayDialog("PopcornFX Setup", "\"" + path + "\" does not hold a package.json for " + targetPackage + ".", "OK");
					return false;
				}
			}
			else
			{
				path = EditorUtility.OpenFilePanelWithFilters("Select the " + targetPackage + " archive", startFolder, new string[] { "Package archive", "tgz" });
				if (string.IsNullOrEmpty(path))
					return false;
				if (!Path.GetFileName(path).Contains(targetPackage) &&
					!EditorUtility.DisplayDialog("PopcornFX Setup", "\"" + Path.GetFileName(path) + "\" does not look like " + targetPackage + ". Add it anyway?", "Add", "Cancel"))
					return false;
			}
			_StartAdd("file:" + path.Replace('\\', '/'), targetPackage);
			return true;
		}

		//----------------------------------------------------------------------------

		private static string _GetSiblingFolder(PackageInfo basePackage)
		{
			if (basePackage == null || string.IsNullOrEmpty(basePackage.resolvedPath))
				return Application.dataPath;

			string parent = Path.GetDirectoryName(basePackage.resolvedPath);

			return string.IsNullOrEmpty(parent) ? Application.dataPath : parent.Replace('\\', '/');
		}

		//----------------------------------------------------------------------------

		private static bool _IsPackageFolder(string folder, string packageName)
		{
			string manifest = Path.Combine(folder, "package.json");

			if (!File.Exists(manifest))
				return false;
			return File.ReadAllText(manifest).Contains("\"" + packageName + "\"");
		}

		//----------------------------------------------------------------------------

		private static void _StartAdd(string identifier, string targetPackage)
		{
			m_Request = Client.Add(identifier);
			m_RequestPackage = targetPackage;
			EditorApplication.update += _PollRequest;
			Debug.Log("[PopcornFX] Installing " + targetPackage + " from " + identifier);
		}

		//----------------------------------------------------------------------------

		private static void _PollRequest()
		{
			if (m_Request == null || !m_Request.IsCompleted)
				return;

			AddRequest	request = m_Request;
			string		targetPackage = m_RequestPackage;

			m_Request = null;
			m_RequestPackage = null;
			EditorApplication.update -= _PollRequest;

			if (request.Status == StatusCode.Success)
				Debug.Log("[PopcornFX] Installed " + request.Result.name + "@" + request.Result.version + ".");
			else
				Debug.LogError("[PopcornFX] Could not install " + targetPackage + ": " + (request.Error != null ? request.Error.message : "unknown error."));
			PKFxSetup.InvalidateSteps();
		}
	}
}
