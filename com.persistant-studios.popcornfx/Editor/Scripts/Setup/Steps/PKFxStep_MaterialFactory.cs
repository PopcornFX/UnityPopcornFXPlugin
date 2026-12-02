//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using UnityEditor;

namespace PopcornFX
{
	public class PKFxStep_MaterialFactory : IPKFxSetupStep
	{
		public string Title { get { return "Material factory"; } }
		public string Description { get { return "Resolves the shaders used by the baked effects. It must match the render pipeline of the project."; } }
		public int Order { get { return PKFxSetupOrder.Rendering; } }
		public bool CanAutoFix { get { return true; } }

		//----------------------------------------------------------------------------

		public SSetupCheck Check()
		{
			PKFxSettings.ERenderPipeline			pipeline = PKFxSettings.CheckRenderPipeline();
			PKFxMaterialFactoryRegistry.SFactoryEntry	entry;

			if (!PKFxMaterialFactoryRegistry.TryGetEntry(pipeline, out entry))
				return SSetupCheck.NeedsUser("No factory registered for " + pipeline + ", install the render pipeline package first.");

			PKFxMaterialFactory factory = PKFxSettings.AssignedMaterialFactory;

			if (factory == null)
				return SSetupCheck.Error("No material factory assigned to the PopcornFX settings.");
			if (factory.GetType() != entry.m_Type)
				return SSetupCheck.Error("The assigned factory is a " + factory.GetType().Name + " but the project renders with " + pipeline + ".");
			return SSetupCheck.Ok(AssetDatabase.GetAssetPath(factory));
		}

		//----------------------------------------------------------------------------

		public SSetupFix Fix()
		{
			PKFxSettings.ERenderPipeline			pipeline = PKFxSettings.CheckRenderPipeline();
			PKFxMaterialFactoryRegistry.SFactoryEntry	entry;

			if (!PKFxMaterialFactoryRegistry.TryGetEntry(pipeline, out entry))
				return SSetupFix.Failed("Fix the render pipeline package step first.");

			PKFxMaterialFactory factory = PKFxMaterialFactoryRegistry.GetOrCreateAsset(pipeline);

			if (factory == null)
				return SSetupFix.Failed("Could not create the " + pipeline + " material factory asset.");

			PKFxSettings.MaterialFactory = factory;
			EditorUtility.SetDirty(PKFxSettings.Instance);
			AssetDatabase.SaveAssets();
			return SSetupFix.Applied("Assigned \"" + AssetDatabase.GetAssetPath(factory) + "\" to the PopcornFX settings.");
		}
	}
}
