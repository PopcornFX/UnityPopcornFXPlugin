//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------

namespace PopcornFX
{
	public enum ESetupStatus
	{
		Ok,
		Warning,
		NeedsUser,
		Error,
	}

	//----------------------------------------------------------------------------

	public struct SSetupCheck
	{
		public ESetupStatus	m_Status;
		public string		m_Message;

		public static SSetupCheck Ok(string message = null)
		{
			return new SSetupCheck { m_Status = ESetupStatus.Ok, m_Message = message };
		}

		public static SSetupCheck Warning(string message)
		{
			return new SSetupCheck { m_Status = ESetupStatus.Warning, m_Message = message };
		}

		public static SSetupCheck Error(string message)
		{
			return new SSetupCheck { m_Status = ESetupStatus.Error, m_Message = message };
		}

		public static SSetupCheck NeedsUser(string message)
		{
			return new SSetupCheck { m_Status = ESetupStatus.NeedsUser, m_Message = message };
		}
	}

	//----------------------------------------------------------------------------

	public struct SSetupFix
	{
		public bool		m_Success;
		public bool		m_NeedsReimport;
		public bool		m_NeedsRestart;
		public string	m_Message;

		public static SSetupFix Failed(string message)
		{
			return new SSetupFix { m_Success = false, m_Message = message };
		}

		public static SSetupFix Applied(string message = null)
		{
			return new SSetupFix { m_Success = true, m_Message = message };
		}

		public static SSetupFix AppliedNeedsReimport(string message = null)
		{
			return new SSetupFix { m_Success = true, m_NeedsReimport = true, m_Message = message };
		}

		public static SSetupFix AppliedNeedsRestart(string message = null)
		{
			return new SSetupFix { m_Success = true, m_NeedsRestart = true, m_Message = message };
		}
	}

	//----------------------------------------------------------------------------

	// Steps run in ascending order: a step must never depend on a higher bucket.
	public static class PKFxSetupOrder
	{
		public const int	Environment	= 0;	// editor version, packages
		public const int	Project		= 100;	// player and project settings
		public const int	Assets		= 200;	// settings asset, folders
		public const int	Rendering	= 300;	// material factory, layers, shaders
		public const int	Content		= 400;	// source pack, effects
	}

	//----------------------------------------------------------------------------

	// Implementations are discovered by reflection across all loaded assemblies, so they need
	// a public parameterless constructor and must be stateless.
	public interface IPKFxSetupStep
	{
		string	Title { get; }
		string	Description { get; }
		int		Order { get; }
		bool	CanAutoFix { get; }

		SSetupCheck	Check();
		SSetupFix	Fix();
	}

	//----------------------------------------------------------------------------

	// For steps whose fix is worth running even when the check already passes, such as
	// preparing a scene that does not spawn effects yet. The wizard offers it as a plain
	// action, never as something to correct.
	public interface IPKFxSetupOptionalFix
	{
		string OptionalFixLabel { get; }
	}
}
